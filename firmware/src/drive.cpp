// SABIÁ - envio do registro ao Google Drive (RF11).
//
// Manda o arquivo de cada dia já encerrado para um Google Apps Script
// (tools/drive/Codigo.gs), que grava numa planilha por semana. O dia só é
// marcado como enviado depois de o script confirmar; enquanto não confirma,
// o arquivo não é apagado do cartão e o envio é tentado de novo.
//
// Pelo mesmo script vão o e-mail de alerta (uma rega que não aconteceu) e um
// sinal de vida a cada 5 min: se o sinal parar, o script avisa que o
// controlador sumiu.
//
// Roda na tarefa da nuvem: a conversa com a internet leva segundos e não pode
// atrasar as válvulas nem a página. A trava só fecha para ler o arquivo, marcar
// o envio e guardar o resultado.

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "Alertas.h"
#include "sistema.h"

namespace sabia {

constexpr uint32_t INTERVALO_VERIFICACAO_MS = 60000;
constexpr uint32_t DIAS_PARA_TRAS = 60;
constexpr size_t TAMANHO_MAX_ARQUIVO = 60000;
constexpr uint16_t ESPERA_DRIVE_MS = 45000;  // o Apps Script pode demorar
constexpr uint16_t ESPERA_ALERTA_MS = 15000;
// Sinal de vida para o script avisar da falta de energia: ele espera dois sinais perdidos.
constexpr uint32_t INTERVALO_SINAL_MIN = 5;
constexpr uint32_t INTERVALO_SINAL_MS = INTERVALO_SINAL_MIN * 60UL * 1000UL;
constexpr uint32_t ESPERA_FALHA_ALERTA_MS = 5UL * 60UL * 1000UL;
// Espera os avisos pararem de chegar, para vários setores virarem um e-mail só.
constexpr uint32_t ESPERA_JUNTAR_MS = 60UL * 1000UL;
// Como na previsão: logo depois de ligar o Wi-Fi conecta antes de haver internet.
constexpr uint32_t ESPERA_APOS_LIGAR_MS = 3UL * 60UL * 1000UL;

static uint32_t ultimaVerificacaoMs = 0, ultimaRodadaMs = 0;
static bool houveRodada = false, rodadaEmCurso = false;
static bool hojeNaRodada = false;  // intervalo menor que 24 h: a rodada manda também o dia de hoje
static char ultimoErro[64] = "";
static volatile bool pedidoAgora = false;
// Lidos pelo loop (LED) e pela página enquanto a tarefa da nuvem envia.
static volatile uint32_t inicioEnvioMs = 0;
static volatile bool houveEnvio = false, envioFalhou = false;
// Alertas. A fila e os tempos são mexidos com a trava fechada.
static FilaAlertas fila;
static uint32_t ultimoSinalMs = 0, falhaAlertaMs = 0, ultimoAlertaMs = 0;
static bool houveSinal = false, alertaFalhou = false;
static uint32_t pedidoDeSinal = 0;  // muda quando os ajustes pedem um sinal novo, mesmo no meio de um envio
static bool vigiado = false;  // o script está esperando o nosso sinal
static char erroAlerta[64] = "";

uint32_t driveUltimoDiaEnviado() { return memoria.getULong("driveDia", 0); }
const char* driveUltimoErro() { return ultimoErro; }
bool driveEnvioRecente(uint32_t agoraMs) {
  uint32_t inicio = inicioEnvioMs;
  // Diferença com sinal: o envio pode ter começado depois de `agoraMs` ser lido.
  return houveEnvio && !envioFalhou && static_cast<int32_t>(agoraMs - inicio) < 60000;
}
bool driveFalhou() { return envioFalhou; }

// Acha o próximo dia a enviar e lê o arquivo dele. Com a trava fechada.
static bool proximoArquivo(uint32_t& dia, String& conteudo, String& url) {
  Trava t;
  if (!ajustes.drive) return false;
  uint32_t hoje = registroHoje().dia();
  if (hoje == 0) return false;  // sem relógio
  url = ajustes.driveUrl;
  uint32_t enviado = driveUltimoDiaEnviado();
  uint32_t primeiro = hoje > DIAS_PARA_TRAS ? hoje - DIAS_PARA_TRAS : 1;
  if (enviado + 1 > primeiro) primeiro = enviado + 1;
  for (dia = primeiro; dia < hoje; dia++) {
    if (registroLerDia(dia, conteudo, TAMANHO_MAX_ARQUIVO)) return true;
  }
  // Nada para trás: anota que está em dia, para a limpeza do cartão seguir.
  if (hoje > 0 && enviado + 1 < hoje) memoria.putULong("driveDia", hoje - 1);
  return false;
}

static String comParametro(const String& url, const char* parametro) {
  return url + (url.indexOf('?') < 0 ? "?" : "&") + parametro;
}

// Tempos curtos para os alertas. O envio do dia fica com os da biblioteca.
static void limitar(WiFiClientSecure& cliente, HTTPClient& http, uint16_t esperaMs) {
  http.setTimeout(esperaMs);
  if (esperaMs >= ESPERA_DRIVE_MS) return;
  cliente.setTimeout(8);  // segundos
  http.setConnectTimeout(8000);
}

// POST no Apps Script. Devolve true se ele respondeu "ok"; senão, o motivo em `erro`.
static bool postar(const String& destino, const String& corpo, uint16_t esperaMs, char* erro, size_t tamanho) {
  String confirmacao, resposta;
  int codigo;
  {
    WiFiClientSecure cliente;
    cliente.setInsecure();  // sem conferir o certificado: o ESP não guarda as autoridades do Google
    HTTPClient http;
    // O redirecionamento é seguido à mão: a biblioteca repetiria no GET o
    // Content-Length do POST, sem corpo, e o Google recusa ou fica esperando.
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    limitar(cliente, http, esperaMs);
    if (!http.begin(cliente, destino)) {
      snprintf(erro, tamanho, "endereco invalido");
      return false;
    }
    http.addHeader("Content-Type", "text/plain; charset=utf-8");
    codigo = http.POST(corpo);
    if (codigo == 302 || codigo == 303) confirmacao = http.getLocation();
    else if (codigo > 0) resposta = http.getString();
    http.end();
  }
  // O Apps Script já gravou; a resposta dele fica em outro endereço.
  if (confirmacao.length() > 0) {
    WiFiClientSecure cliente;
    cliente.setInsecure();
    HTTPClient http;
    limitar(cliente, http, esperaMs);
    if (!http.begin(cliente, confirmacao)) {
      snprintf(erro, tamanho, "endereco de confirmacao invalido");
      return false;
    }
    codigo = http.GET();
    if (codigo > 0) resposta = http.getString();
    http.end();
  }
  if (codigo != 200) {
    snprintf(erro, tamanho, "sem resposta do Drive (codigo %d)", codigo);
    return false;
  }
  if (resposta.indexOf("\"ok\":true") < 0) {
    snprintf(erro, tamanho, "o script nao confirmou o envio");
    return false;
  }
  erro[0] = 0;
  return true;
}

// O motivo da falha é lido pela página, em outra tarefa: só é escrito com a trava.
static void guardarErro(char (&destino)[64], const char* motivo) {
  Trava t;
  snprintf(destino, sizeof(destino), "%s", motivo);
}

static bool transmitir(uint32_t dia, const String& conteudo, const String& url) {
  char data[11], parametro[20], motivo[64] = "";
  dataDeDias(dia, data);
  snprintf(parametro, sizeof(parametro), "dia=%s", data);
  bool ok = postar(comParametro(url, parametro), conteudo, ESPERA_DRIVE_MS, motivo, sizeof(motivo));
  guardarErro(ultimoErro, motivo);
  return ok;
}

static bool enviar(uint32_t dia, const String& conteudo, const String& url) {
  inicioEnvioMs = millis();
  envioFalhou = false;
  houveEnvio = true;
  bool ok = transmitir(dia, conteudo, url);
  envioFalhou = !ok;
  return ok;
}

// Botão "Enviar agora". Só marca o pedido; o envio roda no driveTick.
const char* drivePedirEnvio() {
  if (!ajustes.drive) return "Ligue o envio ao Drive e salve antes";
  if (WiFi.status() != WL_CONNECTED) return "Sem Wi-Fi da casa";
  pedidoAgora = true;
  return nullptr;
}

// Manda o dia de hoje até agora, SEM marcar como enviado: depois da meia-noite
// o dia inteiro vai de novo e o script troca as linhas.
static void enviarHoje(bool avisarSucesso = true) {
  uint32_t hoje = 0;
  String conteudo, url;
  bool leu = false;
  {
    Trava t;
    hoje = registroHoje().dia();
    url = ajustes.driveUrl;
    if (hoje != 0) leu = registroLerDia(hoje, conteudo, TAMANHO_MAX_ARQUIVO);
  }
  bool ok = false;
  if (leu) ok = enviar(hoje, conteudo, url);
  else guardarErro(ultimoErro, "ainda sem registro de hoje no cartao");
  if (ok && !avisarSucesso) return;  // envio de rotina: só a falha vai para o histórico
  Trava t;
  char texto[TAMANHO_EVENTO];
  if (avisarSucesso) snprintf(texto, sizeof(texto), "Teste do Drive: %s", ok ? "enviado" : ultimoErro);
  else snprintf(texto, sizeof(texto), "Envio de hoje ao Drive falhou: %s", ultimoErro);
  registrarEvento(texto);
}

// Chamar no laço da tarefa da nuvem. Envia no máximo um arquivo por minuto, para
// os alertas e o clima não esperarem vários envios seguidos.
void driveTick() {
  if (pedidoAgora) {
    pedidoAgora = false;
    enviarHoje();
    houveRodada = false;  // os dias pendentes vão na próxima verificação
    return;
  }
  if (millis() - ultimaVerificacaoMs < INTERVALO_VERIFICACAO_MS) return;
  ultimaVerificacaoMs = millis();
  if (WiFi.status() != WL_CONNECTED) return;

  uint32_t intervaloMs;
  {
    Trava t;
    if (!ajustes.drive) {
      envioFalhou = false;  // envio desligado: não há o que avisar
      return;
    }
    intervaloMs = static_cast<uint32_t>(ajustes.envioHoras * 3600000.0f);
  }
  // Uma rodada começa a cada `envioHoras` e segue, um arquivo por minuto, até acabar a fila.
  if (!rodadaEmCurso && houveRodada && millis() - ultimaRodadaMs < intervaloMs) return;
  if (!rodadaEmCurso) {
    rodadaEmCurso = true;
    houveRodada = true;
    ultimaRodadaMs = millis();
    hojeNaRodada = intervaloMs < 24UL * 3600000UL;
  }

  uint32_t dia = 0;
  String conteudo, url;
  if (!proximoArquivo(dia, conteudo, url)) {
    // Dias encerrados em dia. Com intervalo curto, manda também o de hoje até agora
    // (sem marcar como enviado: depois da meia-noite ele vai inteiro).
    if (hojeNaRodada) {
      hojeNaRodada = false;
      enviarHoje(false);
    }
    rodadaEmCurso = false;
    return;
  }
  if (enviar(dia, conteudo, url)) {
    Trava t;
    memoria.putULong("driveDia", dia);
    char texto[TAMANHO_EVENTO], data[11];
    dataDeDias(dia, data);
    snprintf(texto, sizeof(texto), "Registro de %s enviado ao Drive", data);
    registrarEvento(texto);
  } else {
    rodadaEmCurso = false;  // falhou: tenta de novo na próxima rodada
  }
}

// ---------------------------------------------------------------------------
// Alertas (e-mail e, pelo script, Telegram)
// ---------------------------------------------------------------------------
void driveAlerta(const char* texto) {
  if (!ajustes.alertas) return;
  DadosTela d = lerDados();
  char comData[FilaAlertas::TAMANHO];
  if (d.temHora) snprintf(comData, sizeof(comData), "%02u/%02u %02u:%02u - %s", d.dia, d.mes, d.hora, d.minuto, texto);
  else snprintf(comData, sizeof(comData), "%s", texto);
  fila.por(comData);
  ultimoAlertaMs = millis();
}

void alertasAtualizarJa() {
  houveSinal = false;  // manda o sinal de vida logo
  alertaFalhou = false;
  pedidoDeSinal++;
}

const char* alertasTestar() {
  if (!ajustes.alertas) return "Ligue os alertas e salve antes";
  if (WiFi.status() != WL_CONNECTED) return "Sem Wi-Fi da casa";
  driveAlerta("Teste dos alertas");
  ultimoAlertaMs = millis() - ESPERA_JUNTAR_MS;  // o teste sai na hora
  alertaFalhou = false;
  return nullptr;
}

int alertasUltimoSinalMin() { return houveSinal ? static_cast<int>((millis() - ultimoSinalMs) / 60000UL) : -1; }
const char* alertasErro() { return erroAlerta; }

// Chamar no laço da tarefa da nuvem. Um envio por vez: primeiro os avisos da fila,
// depois o sinal de vida. Ao desligar o alerta, avisa o script para não achar
// que o controlador sumiu.
void alertasTick() {
  uint32_t agora = millis();
  if (agora < ESPERA_APOS_LIGAR_MS || WiFi.status() != WL_CONNECTED) return;
  String url, texto;
  FilaAlertas enviando;
  bool desligar = false;
  uint32_t pedido = 0;
  {
    Trava t;
    if (!ajustes.alertas) {
      fila.limpar();
      if (ajustes.driveUrl[0] == 0) vigiado = false;
      if (!vigiado) {
        erroAlerta[0] = 0;
        return;
      }
      desligar = true;
    }
    if (alertaFalhou && agora - falhaAlertaMs < ESPERA_FALHA_ALERTA_MS) return;
    if (fila.tamanho() > 0) {
      if (millis() - ultimoAlertaMs < ESPERA_JUNTAR_MS) return;
      enviando = fila;
    } else if (!desligar && houveSinal && agora - ultimoSinalMs < INTERVALO_SINAL_MS) {
      return;
    }
    url = ajustes.driveUrl;
    pedido = pedidoDeSinal;
  }
  // O Google recusa um POST sem corpo, por isso o sinal também leva texto.
  char vivo[24];
  snprintf(vivo, sizeof(vivo), "vivo=1&cada=%lu", static_cast<unsigned long>(INTERVALO_SINAL_MIN));
  const char* parametro = desligar ? "vivo=0" : vivo;
  bool sinal = enviando.tamanho() == 0;
  if (sinal) {
    texto = "vivo";
  } else {
    parametro = "alerta=1";
    for (uint8_t i = 0; i < enviando.tamanho(); i++) texto += String(enviando.item(i)) + "\n";
  }
  char motivo[64] = "";
  bool ok = postar(comParametro(url, parametro), texto, ESPERA_ALERTA_MS, motivo, sizeof(motivo));
  Trava t;
  snprintf(erroAlerta, sizeof(erroAlerta), "%s", motivo);
  alertaFalhou = !ok;
  if (!ok) {
    falhaAlertaMs = millis();
  } else if (desligar) {
    vigiado = false;
  } else if (sinal) {
    vigiado = true;
    houveSinal = pedido == pedidoDeSinal;  // pediram outro durante o envio: manda de novo
    ultimoSinalMs = millis();
  } else {
    for (uint8_t i = 0; i < enviando.tamanho(); i++) fila.remover(enviando.item(i));
    registrarEvento("Alerta enviado");
  }
}

}  // namespace sabia
