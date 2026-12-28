// SABIÁ - firmware principal
//
// Fila de setores e sequência válvula/bomba, com tela, encoder, relógio e
// pluviômetro. Também aceita comandos pelo monitor serial (115200):
//   l        liga um setor em duas etapas: pergunta o setor e depois o tempo
//   l N S    atalho: liga o setor N por S segundos
//   c S      ciclo: todos os setores, S segundos cada
//   p        pula o setor atual
//   x N      para o setor N (ou tira da fila)
//   s        para tudo
//   ?        mostra o estado
// Agenda (programas A, B e C):
//   a                  mostra a agenda
//   g A on|off         liga ou desliga o programa
//   g A h 1 06:00      horário de início 1 a 4 ("-" apaga)
//   g A d 0101010      dias, de domingo a sábado; ou: impar | par | int 3
//   g A t 3 25         setor 3 por 25 min (0 tira do programa; * = todos)
//   g A % 80           ajuste de 5 a 200 %
//   g A run            inicia o programa agora
//   chuva 3            não rega por 3 dias (0 cancela)
//   hora 2026-11-12 19:55   acerta o relógio
// Queda de energia:
//   retomar | cancelar   durante a espera depois que a energia volta
//   reiniciar            reinicia o ESP (para testar a retomada)
// Rede e página web:
//   wifi                 mostra a rede e o endereço da página
//   wifi NOME SENHA      troca o Wi-Fi da casa (nome sem espaços)
//   senha padrao         volta a senha da página para a de fábrica
// Teste:
//   testar watchdog      trava o loop de propósito; o ESP deve reiniciar em 15 s

#include <Arduino.h>
#include <Preferences.h>
#include <RTClib.h>
#include <SPI.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_idf_version.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <time.h>

#include "Agenda.h"
#include "Controlador.h"
#include "Medidor.h"
#include "Retomada.h"
#include "interface.h"
#include "pinos.h"
#include "sistema.h"

using namespace sabia;

class SaidasReles : public Saidas {
 public:
  void valvula(uint8_t setor, bool aberta) override {
    if (setor < 1 || setor > NUM_SETORES) return;
    escrever(PINOS_SETORES[setor - 1], aberta);
  }
  // Com "usar bomba" desligado nos ajustes, o relé da bomba nunca liga.
  void bomba(bool ligada) override { escrever(PINO_BOMBA, ligada && ajustes.usarBomba); }

 private:
  static void escrever(uint8_t pino, bool ligado) {
    digitalWrite(pino, ligado ? RELE_LIGADO : RELE_DESLIGADO);
  }
};

// RF15: se o loop parar de rodar por 15 s, o watchdog reinicia o ESP. As saídas
// voltam desligadas (RF14) e a rega segue pela retomada, depois da espera.
constexpr uint32_t WATCHDOG_S = 15;
constexpr uint32_t MAGICO_CAIXA_PRETA = 0x5AB1A002;  // muda quando a struct muda
namespace sabia { RTC_NOINIT_ATTR CaixaPreta caixaPreta; }  // o extern de sistema.h está em sabia::

static SaidasReles saidas;
Ajustes sabia::ajustes;
Controlador sabia::controlador(saidas);
Agenda sabia::agenda(sabia::controlador);
Retomada sabia::retomada;
Preferences sabia::memoria;

// Trava entre o loop e a tarefa do servidor web (ver sistema.h).
static SemaphoreHandle_t trava = nullptr;
void sabia::travar() { if (trava != nullptr) xSemaphoreTake(trava, portMAX_DELAY); }
void sabia::destravar() { if (trava != nullptr) xSemaphoreGive(trava); }

static uint32_t reiniciarEmMs = 0;
void sabia::pedirReinicio() { reiniciarEmMs = millis() + 800; if (reiniciarEmMs == 0) reiniciarEmMs = 1; }
static PontoSalvo ultimoPonto;     // o que está gravado na memória
static uint32_t ultimoPontoMs = 0;

#ifdef SABIA_SIMULADOR
static RTC_DS1307 rtc;  // o Wokwi só tem o DS1307
#else
static RTC_DS3231 rtc;
#endif
static bool temRtc = false;
static bool rtcPerdeuHora = false;
static bool relerRelogio = false;  // o RTC foi acertado: a leitura guardada está velha
static bool horaPelaInternet = false;  // sem RTC, usando a hora da internet  // o RTC parou sem energia: bateria fraca ou faltando

// Pluviômetro: cada basculada fecha o reed e gera um pulso.
static volatile uint32_t pulsosChuva = 0;
static volatile uint32_t ultimoPulsoMs = 0;
static uint32_t pulsosInicioDoDia = 0;
static uint8_t diaAtual = 0;

static void IRAM_ATTR isrPluviometro() {
  uint32_t agora = millis();
  if (agora - ultimoPulsoMs < 80) return;  // filtro de repique do reed
  ultimoPulsoMs = agora;
  pulsosChuva = pulsosChuva + 1;
}

// RF14: o nível de "desligado" vai para o registrador antes de o pino virar
// saída, para nenhum relé pulsar no boot.
static void configurarSaidaSegura(uint8_t pino) {
  gpio_set_level(static_cast<gpio_num_t>(pino), RELE_DESLIGADO);
  pinMode(pino, OUTPUT);
}

DadosTela sabia::lerDados() {
  // O relógio é lido no máximo 4 vezes por segundo, para não ocupar o I2C.
  static DadosTela d;
  static uint32_t ultimaLeituraMs = 0;
  bool lerRelogio = relerRelogio || !d.temHora || millis() - ultimaLeituraMs >= 250;
  bool leu = false;
  uint16_t ano = 0;
  uint8_t mes = 0, dia = 0, hora = 0, minuto = 0, segundo = 0;
  if (lerRelogio && temRtc) {
    DateTime agora = rtc.now();
    ano = agora.year(); mes = agora.month(); dia = agora.day();
    hora = agora.hour(); minuto = agora.minute(); segundo = agora.second();
    leu = true;
    horaPelaInternet = false;
  } else if (lerRelogio) {
    // Plano B, sem o RTC: a hora da internet (NTP), se já chegou. Sem internet
    // depois de uma queda de energia, fica sem hora até ela voltar.
    time_t s = time(nullptr);
    struct tm t;
    localtime_r(&s, &t);
    if (t.tm_year + 1900 >= 2024) {
      ano = static_cast<uint16_t>(t.tm_year + 1900); mes = static_cast<uint8_t>(t.tm_mon + 1);
      dia = static_cast<uint8_t>(t.tm_mday); hora = static_cast<uint8_t>(t.tm_hour);
      minuto = static_cast<uint8_t>(t.tm_min); segundo = static_cast<uint8_t>(t.tm_sec);
      leu = true;
      horaPelaInternet = true;
    }
  }
  if (leu) {
    ultimaLeituraMs = millis();
    relerRelogio = false;
    d.temHora = true;
    d.hora = hora;
    d.minuto = minuto;
    d.segundo = segundo;
    d.dia = dia;
    d.mes = mes;
    d.agora.ano = ano;
    d.agora.mes = d.mes;
    d.agora.dia = d.dia;
    d.agora.hora = d.hora;
    d.agora.minuto = d.minuto;
    if (d.dia != diaAtual) {  // virou o dia: zera a chuva de hoje
      diaAtual = d.dia;
      pulsosInicioDoDia = pulsosChuva;
    }
  }
  // Com relógio, a chuva de hoje vem do registro (que sobrevive a um reinício);
  // sem relógio, é a contagem desde que o controlador ligou.
  d.chuvaMm = d.temHora ? registroChuvaHojeMm() : (pulsosChuva - pulsosInicioDoDia) * ajustes.mmPorBasculada;
  return d;
}

bool sabia::temRelogio() { return temRtc; }
bool sabia::relogioPerdeuHora() { return rtcPerdeuHora; }
bool sabia::horaDaInternet() { return horaPelaInternet; }

bool sabia::acertarRelogio(uint16_t ano, uint8_t mes, uint8_t dia, uint8_t hora, uint8_t minuto, uint8_t segundo) {
  if (!temRtc || ano < 2024 || ano > 2099 || mes < 1 || mes > 12 || dia < 1 || dia > 31 || hora > 23 || minuto > 59 || segundo > 59) return false;
  rtc.adjust(DateTime(ano, mes, dia, hora, minuto, segundo));  // também apaga o aviso de parada do RTC
  relerRelogio = true;
  rtcPerdeuHora = false;
  return true;
}

// ---------------------------------------------------------------------------
// Vento na aspersão: decide se os setores de aspersão das regas automáticas
// esperam (ver lib/Irrigacao/src/Vento.h). O vento vem do anemômetro, se
// ligado; senão, da previsão.
// ---------------------------------------------------------------------------
static DecisaoVento decisaoVento;

float sabia::ventoAgoraMs(bool rajada) {
  if (ajustes.anemometroAtivo) return rajada ? anemometroRajadaMs() : anemometroMediaMs();
  return previsaoVentoMs(rajada);
}

const char* sabia::ventoFonte() {
  if (ajustes.anemometroAtivo) return isnan(anemometroMediaMs()) ? nullptr : "anemometro";
  return isnan(previsaoVentoMs(false)) ? nullptr : "previsao";
}

FaseVento sabia::ventoFase() { return decisaoVento.fase(); }
uint32_t sabia::ventoRestanteMin() { return decisaoVento.restanteMin(millis()); }

static void cuidarDoVento(uint32_t agora) {
  bool rajada = ajustes.vento.usarRajada;
  float v = ventoAgoraMs(rajada);
  PrevisaoVento previsao;
  previsaoVentoHoras(previsao, rajada);
  FaseVento antes = decisaoVento.fase();
  bool segurar = decisaoVento.tick(agora, v, previsao, controlador.temAspersaoAutomaticaNaFila(), ajustes.vento);
  controlador.segurarAspersao(segurar);
  FaseVento depois = decisaoVento.fase();
  if (depois == antes) return;
  char texto[TAMANHO_EVENTO];
  switch (depois) {
    case FaseVento::Esperando:
      snprintf(texto, sizeof(texto), "Vento forte (%.1f m/s): aspersao esperando", static_cast<double>(v));
      break;
    case FaseVento::AguardandoQueda:
      snprintf(texto, sizeof(texto), "Vento: previsao de queda, esperando %lu min", static_cast<unsigned long>(decisaoVento.restanteMin(agora)));
      break;
    case FaseVento::Liberado:
      snprintf(texto, sizeof(texto), "Vento ainda forte (%.1f m/s): aspersao rega assim mesmo", static_cast<double>(v));
      break;
    case FaseVento::Livre:
      if (antes != FaseVento::Esperando && antes != FaseVento::AguardandoQueda) return;
      if (!controlador.temAspersaoAutomaticaNaFila()) return;
      snprintf(texto, sizeof(texto), "Vento baixou: aspersao liberada");
      break;
  }
  registrarEvento(texto);
}

static void mostrarEstado() {
  DadosTela d = lerDados();
  if (d.temHora) Serial.printf("[%02u:%02u] ", d.hora, d.minuto);
  else Serial.printf("[%lu s] ", millis() / 1000UL);
  Serial.print(nomeEstado(controlador.estado()));
  if (controlador.setorAtivo() != 0) {
    Serial.printf(" | setor %u, faltam %lu s", controlador.setorAtivo(),
                  static_cast<unsigned long>(controlador.restanteS()));
  }
  Serial.print(" | fila:");
  if (controlador.tamanhoFila() == 0) Serial.print(" vazia");
  for (size_t i = 0; i < controlador.tamanhoFila(); i++) {
    Pedido p = controlador.itemFila(i);
    Serial.printf(" %u(%lus)", p.setor, static_cast<unsigned long>(p.duracaoS));
  }
  Serial.printf(" | chuva %.1f mm\r\n", d.chuvaMm);
}

// ---------------------------------------------------------------------------
// Agenda: gravação na memória do ESP (NVS) e comandos
// ---------------------------------------------------------------------------
constexpr uint8_t VERSAO_AGENDA = 1;

void sabia::salvarAgenda() {
  memoria.putUChar("ver", VERSAO_AGENDA);
  memoria.putBytes("prog", agenda.programas(), sizeof(Programa) * NUM_PROGRAMAS);
  memoria.putULong("susp", agenda.suspensoAteDia());
}

static void carregarAgenda() {
  bool valida = memoria.getUChar("ver", 0) == VERSAO_AGENDA &&
                memoria.getBytesLength("prog") == sizeof(Programa) * NUM_PROGRAMAS;
  if (valida) {
    memoria.getBytes("prog", agenda.programas(), sizeof(Programa) * NUM_PROGRAMAS);
    agenda.definirSuspensoAteDia(memoria.getULong("susp", 0));
    return;
  }
  // Primeira vez: programa A preenchido como no controlador antigo, mas desligado.
  Programa& a = agenda.programa(0);
  a.inicios[0] = 6 * 60;
  for (auto& m : a.minutosSetor) m = 25;
  salvarAgenda();
}

static void mostrarAgenda() {
  DadosTela d = lerDados();
  for (uint8_t i = 0; i < NUM_PROGRAMAS; i++) {
    const Programa& p = agenda.programa(i);
    Serial.printf("%c [%s] inicios:", 'A' + i, p.ativo ? "ON " : "off");
    bool algum = false;
    for (uint16_t ini : p.inicios) {
      if (ini == SEM_HORARIO) continue;
      Serial.printf(" %02u:%02u", ini / 60, ini % 60);
      algum = true;
    }
    if (!algum) Serial.print(" -");
    Serial.print(" | dias: ");
    if (p.modo == ModoDias::Semana) {
      for (uint8_t dia = 0; dia < 7; dia++) Serial.print((p.diasSemana >> dia) & 1 ? "DSTQQSS"[dia] : '.');
    } else if (p.modo == ModoDias::Impares) Serial.print("impares");
    else if (p.modo == ModoDias::Pares) Serial.print("pares");
    else Serial.printf("a cada %u", p.intervaloDias);
    uint32_t total = agenda.duracaoTotalS(i);
    Serial.printf(" | ajuste %u%% | total %luh%02lu\r\n   setores (min):", p.ajustePct,
                  static_cast<unsigned long>(total / 3600), static_cast<unsigned long>(total % 3600 / 60));
    for (uint8_t st = 0; st < NUM_SETORES; st++) Serial.printf(" %u=%u", st + 1, p.minutosSetor[st]);
    Serial.print("\r\n");
  }
  if (!d.temHora) { Serial.print("Sem relogio: a agenda nao roda.\r\n"); return; }
  uint8_t prog = 0, susp = agenda.diasSuspensos(d.agora);
  uint16_t minuto = 0;
  uint32_t faltam = 0;
  if (susp > 0) Serial.printf("Pausa por chuva: %u dia(s)\r\n", susp);
  if (agenda.proximoInicio(d.agora, prog, minuto, faltam))
    Serial.printf("Proxima rega: programa %c as %02u:%02u (faltam %luh%02lu)\r\n", 'A' + prog, minuto / 60, minuto % 60,
                  static_cast<unsigned long>(faltam / 60), static_cast<unsigned long>(faltam % 60));
  else Serial.print("Nenhuma rega agendada.\r\n");
}

// g <A|B|C> <on|off|h|d|t|%|run> [valores]
static void comandoAgenda(const String& linha) {
  char letra = 0, sub[8] = "", v1[12] = "", v2[12] = "";
  int n = sscanf(linha.c_str(), "g %c %7s %11s %11s", &letra, sub, v1, v2);
  int i = toupper(letra) - 'A';
  if (n < 2 || i < 0 || i >= NUM_PROGRAMAS) { Serial.print("Uso: g A on|off|h|d|t|%|run ...\r\n"); return; }
  Programa& p = agenda.programa(i);
  String s(sub);
  bool ok = true;
  if (s == "on") p.ativo = true;
  else if (s == "off") p.ativo = false;
  else if (s == "run") {
    Serial.print(agenda.iniciarPrograma(i) ? "Programa iniciado\r\n" : "Programa sem setores\r\n");
    return;
  } else if (s == "h" && n >= 4) {
    int slot = atoi(v1), hh = 0, mm = 0;
    if (slot < 1 || slot > INICIOS_POR_PROGRAMA) ok = false;
    else if (v2[0] == '-') p.inicios[slot - 1] = SEM_HORARIO;
    else if (sscanf(v2, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) p.inicios[slot - 1] = hh * 60 + mm;
    else ok = false;
  } else if (s == "d" && n >= 3) {
    String d(v1);
    if (d == "impar") p.modo = ModoDias::Impares;
    else if (d == "par") p.modo = ModoDias::Pares;
    else if (d == "int" && n >= 4 && atoi(v2) >= 1 && atoi(v2) <= 30) {
      DadosTela agora = lerDados();
      p.modo = ModoDias::Intervalo;
      p.intervaloDias = atoi(v2);
      p.diaReferencia = diasDesde2000(agora.agora.ano, agora.agora.mes, agora.agora.dia);
    } else if (d.length() == 7) {
      uint8_t mascara = 0;
      for (uint8_t k = 0; k < 7; k++) if (d[k] != '0' && d[k] != '.') mascara |= 1 << k;
      p.modo = ModoDias::Semana;
      p.diasSemana = mascara;
    } else ok = false;
  } else if (s == "t" && n >= 4) {
    int minutos = atoi(v2);
    if (minutos < 0 || minutos > MINUTOS_MAX_SETOR) ok = false;
    else if (v1[0] == '*') { for (auto& m : p.minutosSetor) m = minutos; }
    else if (atoi(v1) >= 1 && atoi(v1) <= NUM_SETORES) p.minutosSetor[atoi(v1) - 1] = minutos;
    else ok = false;
  } else if (s == "%" && n >= 3 && atoi(v1) >= AJUSTE_MIN && atoi(v1) <= AJUSTE_MAX) {
    p.ajustePct = atoi(v1);
  } else ok = false;

  if (!ok) { Serial.print("Valor invalido. Veja os exemplos no inicio do main.cpp.\r\n"); return; }
  salvarAgenda();
  mostrarAgenda();
}

// ---------------------------------------------------------------------------
// Ponto salvo, para retomar a rega depois de uma queda de energia
// ---------------------------------------------------------------------------
static uint32_t minutoAgora() {
  DadosTela d = lerDados();
  return d.temHora ? minutoAbsoluto(d.agora) : 0;
}

static bool mesmosSetores(const PontoSalvo& a, const PontoSalvo& b) {
  if (a.n != b.n || a.pausada != b.pausada) return false;
  for (uint8_t i = 0; i < a.n; i++) if (a.itens[i].setor != b.itens[i].setor) return false;
  return true;
}

// Grava quando a fila muda (ou a pessoa muda um tempo) e, enquanto rega, uma vez
// por minuto (para o tempo que falta ficar certo sem gastar a memória flash).
static void salvarPontoSePreciso() {
  if (retomada.aguardando()) return;  // não apaga o ponto antes de retomar
  static uint32_t revisaoGravada = 0;
  PontoSalvo atual = capturarPonto(controlador, minutoAgora());
  bool mudou = !mesmosSetores(atual, ultimoPonto) || controlador.revisao() != revisaoGravada;
  bool passouUmMinuto = atual.n > 0 && millis() - ultimoPontoMs >= 60000UL;
  if (!mudou && !passouUmMinuto) return;
  memoria.putBytes("ponto", &atual, sizeof(atual));
  ultimoPonto = atual;
  ultimoPontoMs = millis();
  revisaoGravada = controlador.revisao();
}

// Um setor passou na frente pela tela ou pela página: fica no registro.
static void registrarTrocaNaHora() {
  uint8_t setor = controlador.consumirTrocaNaHora();
  if (setor == 0) return;
  char texto[TAMANHO_EVENTO];
  snprintf(texto, sizeof(texto), "Ordem da rega mudada: setor %u passou na frente", setor);
  registrarEvento(texto);
}

// ---------------------------------------------------------------------------
// Agenda no loop, com a marca do último minuto ligado. É ela que permite fazer
// depois a rega cujo horário passou com a energia fora.
// ---------------------------------------------------------------------------
static uint32_t vistoMin = 0, desdeGravado = 0;
static uint8_t devendoGravado = 0;
static bool perdidosVerificados = false;

static void carregarMarca() {
  vistoMin = memoria.getULong("visto", 0);
  devendoGravado = memoria.getUChar("devendo", 0);
  desdeGravado = memoria.getULong("devDesde", 0);
}

static void verificarPerdidos(const DadosTela& d) {
  perdidosVerificados = true;
  const ConfigRetomada& config = retomada.config();
  if (!config.recuperar) return;
  Perdidos p = agenda.anotarPerdidos(vistoMin, d.agora, config.recuperarMin, config.esperaS / 60UL, devendoGravado, desdeGravado);
  char texto[TAMANHO_EVENTO];
  if (p.tarde != 0) {
    snprintf(texto, sizeof(texto), "Rega das %02u:%02u nao feita: energia voltou tarde", p.horaTarde / 60, p.horaTarde % 60);
    registrarEvento(texto);
    driveAlerta(texto);
  }
  if (p.fazer != 0) {
    snprintf(texto, sizeof(texto), "Rega das %02u:%02u perdida na queda: comeca em %lu min", p.horaFazer / 60, p.horaFazer % 60,
             static_cast<unsigned long>(config.esperaS / 60UL));
    registrarEvento(texto);
  }
}

static void rodarAgenda(const DadosTela& d) {
  bool horaCerta = !rtcPerdeuHora;  // com o relógio parado sem energia, a data não vale
  if (horaCerta && !perdidosVerificados) verificarPerdidos(d);
  unsigned long inicio = agenda.devendoDesdeMin() % 1440UL;
  if (agenda.tick(d.agora, retomada.aguardando())) {
    char texto[TAMANHO_EVENTO];
    snprintf(texto, sizeof(texto), "Rega das %02lu:%02lu comecando agora, com atraso", inicio / 60, inicio % 60);
    registrarEvento(texto);
  }
  if (!horaCerta) return;
  if (agenda.devendo() != devendoGravado || agenda.devendoDesdeMin() != desdeGravado) {
    devendoGravado = agenda.devendo();
    desdeGravado = agenda.devendoDesdeMin();
    memoria.putULong("devDesde", desdeGravado);
    memoria.putUChar("devendo", devendoGravado);
  }
  // Grava uma vez por minuto. O relógio acertado alguns minutos para trás não puxa a marca.
  uint32_t m = minutoAbsoluto(d.agora);
  if (m > vistoMin || vistoMin > m + 60) {
    vistoMin = m;
    memoria.putULong("visto", m);
  }
}

// Pausa por chuva sem o pluviômetro ter contado nada: aviso na página.
static AvisoPluviometro avisoPluv;
bool sabia::avisoPluviometroAtivo() { return avisoPluv.ativo(); }
void sabia::avisoPluviometroDispensar() { avisoPluv.dispensar(); }

static void conferirPluviometro() {
  if (avisoPluv.tick(agenda.suspensoAteDia(), balancoChuva24hMm())) {
    registrarEvento("Pausa por chuva, mas o pluviometro nao marcou nada");
  }
}

static void carregarPonto() {
  if (memoria.getBytesLength("ponto") != sizeof(PontoSalvo)) return;
  memoria.getBytes("ponto", &ultimoPonto, sizeof(ultimoPonto));
  // A parte do setor que regou antes da queda nunca foi registrada (o registro sai
  // quando o setor termina). Entra agora, uma vez só: zera no ponto guardado.
  if (ultimoPonto.n > 0 && ultimoPonto.regadoS > 0) {
    registrarRega(ultimoPonto.itens[0].setor, ultimoPonto.regadoS, true);
    ultimoPonto.regadoS = 0;
    memoria.putBytes("ponto", &ultimoPonto, sizeof(ultimoPonto));
  }
  retomada.iniciar(ultimoPonto, minutoAgora(), millis());
  switch (retomada.estado()) {
    case EstadoRetomada::Aguardando:
      Serial.printf("Energia voltou (fora por %lu min). Retomando o setor %u e mais %u em %lu s.\r\n"
                    "Digite 'retomar' para ir agora ou 'cancelar'.\r\n",
                    static_cast<unsigned long>(retomada.minutosSemEnergia()), retomada.primeiroSetor(),
                    retomada.totalSetores() - 1, static_cast<unsigned long>(retomada.faltamS(millis())));
      break;
    case EstadoRetomada::Descartada:
      Serial.printf("Energia ficou fora por %lu min%s: a rega interrompida nao sera retomada.\r\n",
                    static_cast<unsigned long>(retomada.minutosSemEnergia()), retomada.estavaPausada() ? " (estava pausada)" : "");
      break;
    default:
      break;
  }
}

static const char* textoResultado(Resultado r) {
  switch (r) {
    case Resultado::Aceito: return "na fila";
    case Resultado::SetorInvalido: return "setor invalido (1 a 8)";
    case Resultado::DuracaoInvalida: return "duracao invalida";
    case Resultado::JaNaFila: return "setor ja esta regando ou na fila";
    case Resultado::FilaCheia: return "fila cheia";
    case Resultado::SetorDesativado: return "setor desativado nos ajustes";
  }
  return "?";
}

static void ajuda() {
  Serial.print("Comandos: l | l N S | c S | p | x N | s | ?\r\n"
               "Agenda:   a | g A on/off/h/d/t/%/run | chuva N | hora AAAA-MM-DD HH:MM\r\n"
               "Energia:  retomar | cancelar | reiniciar\r\n"
               "Rede:     wifi | wifi NOME SENHA | senha padrao\r\n> ");
}

// Ligar em duas etapas pelo serial: primeiro o setor, depois o tempo.
enum class Pergunta : uint8_t { Nenhuma, Setor, Tempo };
static Pergunta pergunta = Pergunta::Nenhuma;
static unsigned setorPerguntado = 0;

static void ligar(unsigned setor, unsigned segundos) {
  Serial.printf("Setor %u por %u s: %s\r\n", setor, segundos,
                textoResultado(controlador.pedir(setor, segundos)));
}

static void tratarComando(const String& linha) {
  if (pergunta == Pergunta::Setor) {
    setorPerguntado = linha.toInt();
    if (setorPerguntado < 1 || setorPerguntado > NUM_SETORES) {
      Serial.print("Setor invalido. Cancelado.\r\n> ");
      pergunta = Pergunta::Nenhuma;
      return;
    }
    Serial.printf("Tempo do setor %u, em segundos: ", setorPerguntado);
    pergunta = Pergunta::Tempo;
    return;
  }
  if (pergunta == Pergunta::Tempo) {
    pergunta = Pergunta::Nenhuma;
    ligar(setorPerguntado, linha.toInt());
    Serial.print("> ");
    return;
  }
  if (linha.length() == 0) { Serial.print("> "); return; }

  if (linha == "retomar" || linha == "cancelar") {
    if (!retomada.aguardando()) Serial.print("Nao ha rega esperando para retomar\r\n> ");
    else if (linha == "retomar") { retomada.retomarAgora(); Serial.print("Retomando a rega\r\n> "); }
    else { retomada.cancelar(); Serial.print("Retomada cancelada\r\n> "); }
    return;
  }
  if (linha == "i2c") {
    sensoresVarrerI2c();
    Serial.print("> ");
    return;
  }
  if (linha == "reiniciar") {
    firmwareConfirmar();  // reinício pedido não é defeito
    Serial.print("Reiniciando...\r\n");
    Serial.flush();
    ESP.restart();
  }
  if (linha == "wifi") {
    webMostrarRede(Serial);
    Serial.print("> ");
    return;
  }
  if (linha.startsWith("wifi ")) {
    String resto = linha.substring(5);
    resto.trim();
    int espaco = resto.indexOf(' ');
    String nome = espaco < 0 ? resto : resto.substring(0, espaco);
    String senha = espaco < 0 ? String() : resto.substring(espaco + 1);
    senha.trim();
    if (nome.length() == 0 || nome.length() > 32 || senha.length() > 63) {
      Serial.print("Uso: wifi NOME SENHA\r\n> ");
      return;
    }
    JsonDocument doc;
    configCarregar(doc);
    doc["rede"]["wifiNome"] = nome;
    configGravar(doc);
    memoria.putString("wifiSenha", senha);
    webReconfigurarRede();
    Serial.printf("Wi-Fi trocado para \"%s\". Conectando...\r\n> ", nome.c_str());
    return;
  }
  if (linha == "testar watchdog") {
    // Simula um travamento: o loop para de avisar o watchdog e o ESP reinicia.
    Serial.printf("Travando o programa de proposito. O ESP deve reiniciar em %lu s.\r\n", static_cast<unsigned long>(WATCHDOG_S));
    Serial.flush();
    for (;;) delay(1000);
  }
  if (linha == "senha padrao") {
    webRestaurarSenhaPadrao();
    Serial.print("Senha da pagina voltou para a de fabrica\r\n> ");
    return;
  }
  if (linha.startsWith("chuva")) {
    int dias = linha.substring(5).toInt();
    agenda.suspender(dias < 0 ? 0 : dias, lerDados().agora);
    salvarAgenda();
    Serial.printf("Pausa por chuva: %u dia(s)\r\n> ", agenda.diasSuspensos(lerDados().agora));
    return;
  }
  if (linha.startsWith("hora")) {
    int ano, mes, dia, hh, mm;
    if (temRtc && sscanf(linha.c_str(), "hora %d-%d-%d %d:%d", &ano, &mes, &dia, &hh, &mm) == 5) {
      rtc.adjust(DateTime(ano, mes, dia, hh, mm, 0));
      rtcPerdeuHora = false;
      registrarEvento("Hora acertada pelo serial");
      Serial.print("Relogio acertado\r\n> ");
    } else {
      Serial.print("Uso: hora 2026-11-12 19:55\r\n> ");
    }
    return;
  }
  if (linha.charAt(0) == 'g' && (linha.length() == 1 || linha.charAt(1) == ' ')) {
    comandoAgenda(linha);
    Serial.print("> ");
    return;
  }

  char cmd = linha.charAt(0);
  unsigned a = 0, b = 0;
  int lidos = sscanf(linha.c_str() + 1, "%u %u", &a, &b);

  switch (cmd) {
    case 'l':
      if (lidos < 1) {
        Serial.print("Qual setor (1 a 8)? ");
        pergunta = Pergunta::Setor;
        return;
      }
      if (lidos < 2) {
        setorPerguntado = a;
        Serial.printf("Tempo do setor %u, em segundos: ", a);
        pergunta = Pergunta::Tempo;
        return;
      }
      ligar(a, b);
      break;
    case 'c': {
      uint32_t duracoes[NUM_SETORES];
      for (auto& d : duracoes) d = a;
      uint8_t naFila = controlador.iniciarCiclo(duracoes);
      if (naFila > 0) agenda.cancelarPerdidos();  // o ciclo já rega tudo
      Serial.printf("Ciclo: %u setores na fila\r\n", naFila);
      break;
    }
    case 'p': controlador.pular(); Serial.print("Pulando setor\r\n"); break;
    case 'x': Serial.print(controlador.parar(a) ? "Setor parado\r\n" : "Setor nao encontrado\r\n"); break;
    case 's':
      controlador.pararTudo();
      agenda.cancelarPerdidos();
      Serial.print("Parando tudo\r\n");
      break;
    case '?': mostrarEstado(); break;
    case 'a': mostrarAgenda(); break;
    default: ajuda(); return;
  }
  Serial.print("> ");
}


static void iniciarWatchdog() {
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t config = {};
  config.timeout_ms = WATCHDOG_S * 1000;
  config.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&config) != ESP_OK) esp_task_wdt_init(&config);
#else
  esp_task_wdt_init(WATCHDOG_S, true);
#endif
  esp_task_wdt_add(nullptr);  // vigia a tarefa do loop
}

static const char* nomeDaEtapa(uint8_t e) {
  static const char* const nomes[] = {"-", "trava", "comandos", "retomada", "controlador", "sensores", "registro",
                                      "tela", "ponto", "pagina", "rede", "hora", "drive", "previsao"};
  return e < sizeof(nomes) / sizeof(nomes[0]) ? nomes[e] : "?";
}

static bool reinicioPorErro() {
  esp_reset_reason_t r = esp_reset_reason();
  return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

// Se o reinício foi por erro, diz em que parte cada tarefa estava e como estava a memória.
static void registrarCaixaPreta() {
  if (reinicioPorErro() && caixaPreta.magico == MAGICO_CAIXA_PRETA) {
    char texto[TAMANHO_EVENTO];
    snprintf(texto, sizeof(texto), "Travou em: loop=%s web=%s nuvem=%s", nomeDaEtapa(caixaPreta.etapaLoop),
             nomeDaEtapa(caixaPreta.etapaWeb), nomeDaEtapa(caixaPreta.etapaNuvem));
    registrarEvento(texto);
    snprintf(texto, sizeof(texto), "Memoria %lu KB (min %lu)", static_cast<unsigned long>(caixaPreta.memoriaLivre / 1024),
             static_cast<unsigned long>(caixaPreta.memoriaMinima / 1024));
    registrarEvento(texto);
    snprintf(texto, sizeof(texto), "Pilha: loop %lu web %lu nuvem %lu", static_cast<unsigned long>(caixaPreta.pilhaLoop),
             static_cast<unsigned long>(caixaPreta.pilhaWeb), static_cast<unsigned long>(caixaPreta.pilhaNuvem));
    registrarEvento(texto);
  }
  caixaPreta = CaixaPreta();
  caixaPreta.magico = MAGICO_CAIXA_PRETA;
}

static const char* motivoDoReinicio() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "Controlador ligado";
    case ESP_RST_SW: return "Controlador reiniciado";
    case ESP_RST_TASK_WDT:
    case ESP_RST_INT_WDT:
    case ESP_RST_WDT: return "Reiniciado pelo watchdog (o programa travou)";
    case ESP_RST_PANIC: return "Reiniciado depois de um erro do programa";
    case ESP_RST_BROWNOUT: return "Reiniciado por queda de tensao";
    default: return "Controlador reiniciado";
  }
}

// Registra cada rega quando o setor termina, com o tempo que ficou regando (sem as pausas).
static void acompanharRegas(uint32_t agoraMs) {
  static MedidorRega medidor;
  uint8_t setor = 0;
  uint32_t segundos = 0;
  if (medidor.tick(controlador.setorAtivo(), controlador.pausado(), agoraMs, setor, segundos)) registrarRega(setor, segundos);
}

// Pausa esquecida: o controlador já parou tudo; aqui sai a espera da agenda e vai o aviso.
static void conferirPausaVencida() {
  if (!controlador.consumirPausaVencida()) return;
  agenda.cancelarPendentes();
  if (retomada.aguardando()) retomada.cancelar();
  char texto[TAMANHO_EVENTO];
  snprintf(texto, sizeof(texto), "Rega pausada ha %lu min: parei tudo",
           static_cast<unsigned long>(controlador.config().pausaMaximaS / 60UL));
  registrarEvento(texto);
  driveAlerta(texto);
}

void setup() {
  for (uint8_t pino : PINOS_SETORES) configurarSaidaSegura(pino);
  configurarSaidaSegura(PINO_BOMBA);
  controlador.iniciar();

  Serial.begin(115200);
  Wire.begin(PINO_SDA, PINO_SCL);
  temRtc = rtc.begin(&Wire);
  // O DS3231 marca quando o relógio parou. Com energia na placa ele não para:
  // se parou, foi numa queda de energia com a bateria fraca ou sem bateria.
#ifndef SABIA_SIMULADOR
  rtcPerdeuHora = temRtc && rtc.lostPower();  // o DS1307 do Wokwi não tem essa marca
#endif

  pinMode(PINO_PLUVIOMETRO, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PINO_PLUVIOMETRO), isrPluviometro, FALLING);

  trava = xSemaphoreCreateMutex();
  memoria.begin("sabia", false);
  {
    JsonDocument doc;
    configCarregar(doc);
    configAplicar(doc.as<JsonVariantConst>());
  }
  carregarAgenda();
  carregarMarca();

  interfaceIniciar();
  sensoresIniciar();
  registroIniciar();  // pode levar alguns segundos na primeira vez (formata a memória)
  balancoIniciar();
  registrarEvento(motivoDoReinicio());
  if (reinicioPorErro()) driveAlerta(motivoDoReinicio());
  registrarCaixaPreta();
  // O bootloader voltou para o firmware anterior: avisa uma vez.
  if (firmwareVoltou() && !memoria.getBool("voltaAvisada", false)) {
    memoria.putBool("voltaAvisada", true);
    registrarEvento("Firmware novo nao confirmado: voltou o anterior");
    driveAlerta("Firmware novo nao confirmado: voltou o anterior");
  }

  delay(200);
  Serial.print("\r\nSABIA v" SABIA_VERSAO "\r\n");
  if (!temRtc) Serial.print("Aviso: relogio (RTC) nao encontrado\r\n");
  if (rtcPerdeuHora) {
    Serial.print("Aviso: o relogio (RTC) parou sem energia: troque a bateria e acerte a hora\r\n");
    registrarEvento("Relogio parou sem energia: trocar a bateria do RTC");
    driveAlerta("Relogio parou sem energia: trocar a bateria do RTC");
  }
  carregarPonto();
  {
    char texto[TAMANHO_EVENTO];
    char fora[24] = "";  // "(fora ~21 min)": só quando os dois lados tinham relógio
    if (retomada.tempoForaConhecido()) snprintf(fora, sizeof(fora), " (fora ~%lu min)", static_cast<unsigned long>(retomada.minutosSemEnergia()));
    if (retomada.estado() == EstadoRetomada::Aguardando) {
      snprintf(texto, sizeof(texto), "Energia voltou%s: esperando para retomar", fora);
      registrarEvento(texto);
    } else if (retomada.estado() == EstadoRetomada::Descartada) {
      snprintf(texto, sizeof(texto), "Energia voltou%s: %s", fora, retomada.estavaPausada() ? "pausada, nao retomada" : "rega nao retomada");
      registrarEvento(texto);
      driveAlerta(texto);
    }
  }
  webIniciar();
  ajuda();
  iniciarWatchdog();
}

void loop() {
  esp_task_wdt_reset();
  if (reiniciarEmMs != 0 && static_cast<int32_t>(millis() - reiniciarEmMs) >= 0) {
    firmwareConfirmar();  // reinício pedido não é defeito
    Serial.print("\r\nReiniciando...\r\n");
    Serial.flush();
    ESP.restart();
  }
  caixaPreta.etapaLoop = ETAPA_TRAVA;  // se travar aqui, outra tarefa está segurando a trava
  travar();
  caixaPreta.etapaLoop = ETAPA_COMANDOS;
  static String linha;
  while (Serial.available()) {
    char c = static_cast<char>(Serial.read());
    if (c == '\n' || c == '\r') {
      if (c == '\n' && linha.length() == 0) continue;  // segundo caractere de um \r\n
      Serial.print("\r\n");
      linha.trim();
      tratarComando(linha);
      linha = "";
    } else if (c == 8 || c == 127) {  // apagar
      if (linha.length() > 0) {
        linha.remove(linha.length() - 1);
        Serial.print("\b \b");
      }
    } else if (c >= 32 && linha.length() < 110) {
      linha += c;
      Serial.print(c);  // eco: mostra o que foi digitado
    }
  }

  caixaPreta.etapaLoop = ETAPA_RETOMADA;
  uint32_t agora = millis();
  Estado antes = controlador.estado();
  uint8_t setorAntes = controlador.setorAtivo();
  uint8_t setorRetomado = retomada.primeiroSetor();
  uint32_t faltaS = retomada.restanteS();
  if (retomada.tick(controlador, agora)) {
    Serial.print("\r\nRetomando a rega interrompida\r\n");
    char texto[TAMANHO_EVENTO];
    if (faltaS >= 60) snprintf(texto, sizeof(texto), "Rega interrompida retomada: setor %u, faltam %lu min", setorRetomado, static_cast<unsigned long>((faltaS + 30) / 60));
    else snprintf(texto, sizeof(texto), "Rega interrompida retomada: setor %u, faltam %lu s", setorRetomado, static_cast<unsigned long>(faltaS));
    registrarEvento(texto);
  }
  caixaPreta.etapaLoop = ETAPA_CONTROLADOR;
  controlador.tick(agora);
  conferirPausaVencida();
  if (controlador.estado() != antes || controlador.setorAtivo() != setorAntes) {
    Serial.print("\r\n");
    mostrarEstado();
    Serial.print("> ");
    Serial.print(linha);
  }

  caixaPreta.etapaLoop = ETAPA_SENSORES;
  anemometroTick(agora);
  if (sensoresTick(agora)) {
    Leitura l = sensoresLeitura();
    if (ajustes.anemometroAtivo) {  // só o vento medido vai para o registro, não o da previsão
      l.ventoMs = anemometroMediaMs();
      l.rajadaMs = anemometroRajadaMs();
    }
    registroLeitura(l);
  }
  cuidarDoVento(agora);
  caixaPreta.etapaLoop = ETAPA_REGISTRO;
  registroTick(lerDados(), pulsosChuva);
  acompanharRegas(agora);
  ledTick(agora, controlador.setorAtivo() != 0);

  caixaPreta.etapaLoop = ETAPA_TELA;
  DadosTela dados = lerDados();
  if (dados.temHora) rodarAgenda(dados);  // sem relógio, a agenda não roda
  if (interfaceAtualizar(controlador, agenda, retomada, dados, agora)) salvarAgenda();
  registrarTrocaNaHora();
  caixaPreta.etapaLoop = ETAPA_PONTO;
  conferirPluviometro();
  salvarPontoSePreciso();
  destravar();
  caixaPreta.etapaLoop = ETAPA_NENHUMA;
  static uint32_t ultimaMedidaMs = 0;
  if (millis() - ultimaMedidaMs >= 2000) {  // memória e pilha para a caixa-preta
    ultimaMedidaMs = millis();
    caixaPreta.memoriaLivre = ESP.getFreeHeap();
    caixaPreta.memoriaMinima = ESP.getMinFreeHeap();
    caixaPreta.pilhaLoop = uxTaskGetStackHighWaterMark(nullptr);
  }
  delay(2);  // dá a vez à tarefa do servidor web
}
