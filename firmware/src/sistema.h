// SABIÁ - o que o programa principal compartilha com o servidor web.
//
// O servidor web roda numa tarefa própria, e a conversa com a internet (Drive,
// e-mail, clima e hora) em outra, para que a rede nunca atrase as válvulas nem
// a internet lenta atrase a página. Por isso, tudo o que está aqui só pode ser
// usado com a trava fechada (classe Trava): o loop principal fecha a trava a
// cada volta e as outras tarefas fecham enquanto leem ou alteram algo.
#pragma once

#include <ArduinoJson.h>
#include <Preferences.h>

#include "Agenda.h"
#include "ApiJson.h"
#include "Controlador.h"
#include "Registro.h"
#include "Retomada.h"
#include "interface.h"

namespace sabia {

extern Controlador controlador;
extern Agenda agenda;
extern Retomada retomada;
extern Preferences memoria;
extern Ajustes ajustes;  // a configuração em uso

// Caixa-preta: fica na memória RTC, que sobrevive a um reinício por erro (não a falta de
// energia). Guarda em que parte do programa cada tarefa estava e quanta memória havia,
// para o reinício dizer onde travou.
enum Etapa : uint8_t {
  ETAPA_NENHUMA = 0, ETAPA_TRAVA, ETAPA_COMANDOS, ETAPA_RETOMADA, ETAPA_CONTROLADOR, ETAPA_SENSORES,
  ETAPA_REGISTRO, ETAPA_TELA, ETAPA_PONTO,
  ETAPA_WEB_PAGINA, ETAPA_WEB_REDE, ETAPA_WEB_HORA, ETAPA_WEB_DRIVE, ETAPA_WEB_PREVISAO,
};
struct CaixaPreta {
  uint32_t magico;
  uint8_t etapaLoop, etapaWeb, etapaNuvem;
  uint32_t memoriaLivre, memoriaMinima;  // bytes
  uint32_t pilhaLoop, pilhaWeb, pilhaNuvem;  // menor folga da pilha, em bytes
};
extern CaixaPreta caixaPreta;

void travar();
void destravar();
class Trava {
 public:
  Trava() { travar(); }
  ~Trava() { destravar(); }
  Trava(const Trava&) = delete;
  Trava& operator=(const Trava&) = delete;
};

DadosTela lerDados();
bool temRelogio();
bool relogioPerdeuHora();
bool horaDaInternet();     // sem RTC, a hora vem da internet (plano B)  // o RTC parou numa queda de energia (bateria fraca ou faltando)
bool acertarRelogio(uint16_t ano, uint8_t mes, uint8_t dia, uint8_t hora, uint8_t minuto, uint8_t segundo);
void salvarAgenda();
void pedirReinicio();  // reinicia o ESP daqui a instantes, depois de responder

// Configuração (config.cpp). O documento é o mesmo de GET/PUT /api/config,
// sem os programas e sem as senhas.
void configCarregar(JsonDocument& doc);   // padrão de fábrica + o que está gravado
bool configGravar(JsonDocument& doc);     // tira o que não fica no documento e grava
void configAplicar(JsonVariantConst cfg); // passa a valer para o controlador

// Sensores de clima (sensores.cpp).
void sensoresIniciar();
void sensoresVarrerI2c();               // lista no serial quem responde no I2C
bool sensoresTick(uint32_t agoraMs);     // true quando fez uma leitura nova
const Leitura& sensoresLeitura();        // última leitura; NAN no que não há
const char* sensoresNomeClima();         // "BME280", "BMP280" ou nullptr sem sensor
bool sensoresTemLuz();                   // VEML7700 respondendo

// Registro e histórico (registro.cpp).
void registroIniciar();
void registroTick(const DadosTela& dados, uint32_t pulsosChuva);
void registroLeitura(const Leitura& leitura);
void registrarRega(uint8_t setor, uint32_t segundos, bool interrompida = false);  // interrompida: parte regada antes de uma queda de energia
void registrarEvento(const char* texto);
const RegistroDia& registroHoje();
float registroChuvaHojeMm();
float registroChuvaMesMm();
bool registroTemArmazenamento();
bool registroNoCartao();
int registroUsoPct();                    // -1 se não deu para medir
bool registroHistorico(const char* periodo, JsonObject saida, const char* const nomes[NUM_SETORES]);
bool registroLerDia(uint32_t dia, String& conteudo, size_t limite);  // arquivo de um dia, para o Drive

// Balanço hídrico e adiamento por chuva (balanco.cpp).
void balancoIniciar();
void balancoAplicarAjustes();
void balancoEncher();  // botão "Solo cheio": saldo de todos os setores na capacidade
void balancoTick(const DadosTela& dados);
void balancoChuva(float mm);                       // chuva de agora
void balancoChuvaNaHora(uint32_t horaAbsoluta, float mm);  // chuva antiga, ao reler o registro
void balancoRega(uint8_t setor, uint32_t segundos);
float balancoFecharDia(const RegistroDia& dia);    // devolve a ET0 do dia (NAN sem dados)
void balancoDiasPerdidos();
float balancoEt0Hoje();                            // a da internet, ou a estimativa com a máxima e a mínima até agora
const char* balancoEt0Fonte();                     // "internet", "sensor" ou nullptr sem dado
void balancoEt0Internet(const Et0Internet& novas);  // o que chegou do Open-Meteo
bool balancoConfiavel();
uint8_t balancoSaldoPct(uint8_t setor);
float balancoChuva24hMm();
bool balancoAdiando();                             // choveu o bastante para adiar as regas automáticas

// Envio ao Google Drive e e-mail de alerta (drive.cpp). driveTick e alertasTick
// rodam na tarefa da nuvem; driveAlerta é chamada com a trava fechada.
void driveAlerta(const char* texto);      // põe na fila do e-mail, com a data e a hora
void alertasTick();
void alertasAtualizarJa();                // depois de mudar os ajustes
const char* alertasTestar();              // nullptr se o pedido foi aceito
int alertasUltimoSinalMin();              // -1 se nenhum sinal chegou ao script
const char* alertasErro();                // "" se o último envio deu certo
void driveTick();
const char* drivePedirEnvio();  // "Enviar agora": nullptr se o pedido foi aceito
uint32_t driveUltimoDiaEnviado();
const char* driveUltimoErro();
bool driveEnvioRecente(uint32_t agoraMs);  // um envio começou há menos de 1 min e não falhou
bool driveFalhou();                        // o último envio não deu certo

// Previsão do tempo pelo Open-Meteo (previsao.cpp). previsaoTick roda na tarefa da nuvem.
void previsaoTick();
void previsaoAtualizarJa();                    // depois de mudar os ajustes
float previsaoVentoMs(bool rajada);            // vento de agora pela previsão; NAN sem dado recente
void previsaoVentoHoras(PrevisaoVento& saida, bool rajada);  // próximas horas (0 = agora)
float previsaoChuvaMm(uint8_t horas, uint8_t probMinPct);    // chuva prevista; NAN sem dado recente
bool previsaoAtiva();                          // precisa da previsão (vento ou chuva ligados)
int previsaoIdadeMin();                        // -1 se nunca chegou
const char* previsaoErro();                    // "" se a última consulta deu certo

// Anemômetro de conchas no GPIO 13 (anemometro.cpp).
void anemometroTick(uint32_t agoraMs);
float anemometroMediaMs();                     // média dos últimos 2 min; NAN desligado
float anemometroRajadaMs();                    // maior média de 3 s nos últimos 10 min; NAN desligado

// Firmware novo em teste (firmware.cpp): só é confirmado depois de um tempo funcionando.
constexpr uint32_t FIRMWARE_TESTE_MS = 5UL * 60UL * 1000UL;
bool firmwareEmTeste();     // ainda pode voltar para o anterior
bool firmwareConfirmar();   // true se confirmou agora
bool firmwareVoltou();      // o bootloader já voltou para o anterior alguma vez desde a última atualização

// Aviso do pluviômetro (main.cpp): pausa por chuva sem nada marcado.
bool avisoPluviometroAtivo();
void avisoPluviometroDispensar();

// Espera pelo vento na aspersão (main.cpp).
FaseVento ventoFase();
float ventoAgoraMs(bool rajada);               // do anemômetro, se ligado; senão da previsão
const char* ventoFonte();                      // "anemometro", "previsao" ou nullptr sem leitura
uint32_t ventoRestanteMin();

// LED RGB da placa (led.cpp).
void ledTick(uint32_t agoraMs, bool regando);

// Servidor web e Wi-Fi (web.cpp).
void webIniciar();
void webReconfigurarRede();              // depois de trocar o Wi-Fi
void webMostrarRede(Print& saida);       // estado da rede, para o serial
void webRestaurarSenhaPadrao();

}  // namespace sabia
