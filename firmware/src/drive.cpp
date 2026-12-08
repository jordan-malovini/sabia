// SABIÁ - envio do registro ao Google Drive (RF11).
//
// Manda o arquivo de cada dia já encerrado para um Google Apps Script
// (tools/drive/Codigo.gs), que grava numa planilha por semana. O dia só é
// marcado como enviado depois de o script confirmar; enquanto não confirma,
// o arquivo não é apagado do cartão e o envio é tentado de novo.
//
// Roda na tarefa do servidor web: a conversa com a internet leva segundos e
// não pode atrasar as válvulas. A trava só fecha para ler o arquivo e para
// marcar o envio.

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "sistema.h"

namespace sabia {

constexpr uint32_t INTERVALO_VERIFICACAO_MS = 60000;
constexpr uint32_t DIAS_PARA_TRAS = 60;
constexpr size_t TAMANHO_MAX_ARQUIVO = 60000;
constexpr uint16_t ESPERA_DRIVE_MS = 45000;  // o Apps Script pode demorar

static uint32_t ultimaVerificacaoMs = 0, ultimaRodadaMs = 0;
static bool houveRodada = false, rodadaEmCurso = false;
static bool hojeNaRodada = false;  // intervalo menor que 24 h: a rodada manda também o dia de hoje
static char ultimoErro[64] = "";
static volatile bool pedidoAgora = false;
// Lidos pelo loop (LED) enquanto a tarefa web envia.
static volatile uint32_t inicioEnvioMs = 0;
static volatile bool houveEnvio = false, envioFalhou = false;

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

static bool transmitir(uint32_t dia, const String& conteudo, const String& url) {
  char data[11];
  dataDeDias(dia, data);
  String destino = url + (url.indexOf('?') < 0 ? "?dia=" : "&dia=") + data;
  String confirmacao, resposta;
  int codigo;
  {
    WiFiClientSecure cliente;
    cliente.setInsecure();  // sem conferir o certificado: o ESP não guarda as autoridades do Google
    HTTPClient http;
    // O redirecionamento é seguido à mão: a biblioteca repetiria no GET o
    // Content-Length do POST, sem corpo, e o Google recusa ou fica esperando.
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setTimeout(ESPERA_DRIVE_MS);
    if (!http.begin(cliente, destino)) {
      snprintf(ultimoErro, sizeof(ultimoErro), "endereco invalido");
      return false;
    }
    http.addHeader("Content-Type", "text/plain; charset=utf-8");
    codigo = http.POST(conteudo);
    if (codigo == 302 || codigo == 303) confirmacao = http.getLocation();
    else if (codigo > 0) resposta = http.getString();
    http.end();
  }
  // O Apps Script já gravou; a resposta dele fica em outro endereço.
  if (confirmacao.length() > 0) {
    WiFiClientSecure cliente;
    cliente.setInsecure();
    HTTPClient http;
    http.setTimeout(ESPERA_DRIVE_MS);
    if (!http.begin(cliente, confirmacao)) {
      snprintf(ultimoErro, sizeof(ultimoErro), "endereco de confirmacao invalido");
      return false;
    }
    codigo = http.GET();
    if (codigo > 0) resposta = http.getString();
    http.end();
  }
  if (codigo != 200) {
    snprintf(ultimoErro, sizeof(ultimoErro), "sem resposta do Drive (codigo %d)", codigo);
    return false;
  }
  if (resposta.indexOf("\"ok\":true") < 0) {
    snprintf(ultimoErro, sizeof(ultimoErro), "o script nao confirmou o envio");
    return false;
  }
  ultimoErro[0] = 0;
  return true;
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
  else snprintf(ultimoErro, sizeof(ultimoErro), "ainda sem registro de hoje no cartao");
  if (ok && !avisarSucesso) return;  // envio de rotina: só a falha vai para o histórico
  Trava t;
  char texto[TAMANHO_EVENTO];
  if (avisarSucesso) snprintf(texto, sizeof(texto), "Teste do Drive: %s", ok ? "enviado" : ultimoErro);
  else snprintf(texto, sizeof(texto), "Envio de hoje ao Drive falhou: %s", ultimoErro);
  registrarEvento(texto);
}

// Chamar no laço da tarefa web. Envia no máximo um arquivo por minuto, para
// a página não ficar parada esperando vários envios seguidos.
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

}  // namespace sabia
