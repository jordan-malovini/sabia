// SABIÁ - previsão do tempo pelo Open-Meteo (api.open-meteo.com, grátis, sem chave).
//
// Usada para o vento da aspersão (quando não há anemômetro), para pular um
// início automático quando a previsão é de chuva e para a evaporação (ET0) do
// balanço. A previsão é consultada a cada 15 min e a ET0 a cada hora, só com o
// Wi-Fi da casa e a latitude e a longitude preenchidas. Sem internet, os valores
// ficam vazios, nada é segurado e a ET0 vem do sensor.
// Roda na tarefa da nuvem: a consulta é feita sem a trava; só a cópia dos números a usa.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "sistema.h"

namespace sabia {

constexpr uint32_t INTERVALO_MS = 15UL * 60UL * 1000UL;
constexpr uint32_t INTERVALO_ET0_MS = 60UL * 60UL * 1000UL;
constexpr uint32_t ESPERA_FALHA_MS = 5UL * 60UL * 1000UL;
constexpr uint32_t VALIDADE_MS = 60UL * 60UL * 1000UL;  // mais velha que isso não vale
constexpr uint8_t HORAS = 48;
// Depois de ligar (queda de energia), o roteador/Starlink conecta o Wi-Fi mas ainda
// não tem internet. A primeira consulta espera esse tempo, para não prender a placa.
constexpr uint32_t ESPERA_APOS_LIGAR_MS = 3UL * 60UL * 1000UL;

static float ventoAgora = NAN, rajadaAgora = NAN;
static float ventoH[HORAS], rajadaH[HORAS], chuvaH[HORAS], probH[HORAS];
static uint8_t nHoras = 0;
static uint32_t atualizadaMs = 0, proximaMs = 0, proximaEt0Ms = 0;
static bool temDados = false;
static volatile bool forcar = false, forcarEt0 = false;  // pedidos pela página, lidos pela nuvem
static char erro[64] = "";

static float numero(JsonVariantConst v) { return v.is<float>() ? v.as<float>() : NAN; }

bool previsaoAtiva() {
  return (ajustes.vento.ativo || ajustes.chuvaPrevistaAtiva) && !isnan(ajustes.latitude) && !isnan(ajustes.longitude);
}

static bool recente() { return temDados && millis() - atualizadaMs < VALIDADE_MS; }

void previsaoAtualizarJa() { forcar = forcarEt0 = true; }

// GET no Open-Meteo, com tempos curtos. Devolve o código HTTP (-1 sem conexão).
static int baixar(const char* url, String& corpo) {
  WiFiClientSecure cliente;
  cliente.setTimeout(5);  // segundos: conexão e leitura TLS
  cliente.setInsecure();  // como no Drive: o ESP não guarda as autoridades certificadoras
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(6000);
  int codigo = -1;
  if (http.begin(cliente, url)) {
    codigo = http.GET();
    if (codigo == 200) corpo = http.getString();
    http.end();
  }
  return codigo;
}

// Evaporação de ontem e de hoje, pelo dia do lugar (timezone=auto).
static bool buscarEt0(float lat, float lon) {
  char url[240];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&daily=et0_fao_evapotranspiration&timezone=auto&past_days=1&forecast_days=1",
           static_cast<double>(lat), static_cast<double>(lon));
  String corpo;
  if (baixar(url, corpo) != 200) return false;
  JsonDocument doc;
  if (deserializeJson(doc, corpo) != DeserializationError::Ok) return false;
  Et0Internet novas;
  if (lerEt0OpenMeteo(doc.as<JsonVariantConst>(), novas) == 0) return false;
  Trava t;
  balancoEt0Internet(novas);
  return true;
}

void previsaoTick() {
  uint32_t agora = millis();
  // Depois de ligar, espera mesmo que os ajustes tenham pedido a consulta já
  // (eles são aplicados no boot).
  if (agora < ESPERA_APOS_LIGAR_MS) return;
  if (WiFi.status() != WL_CONNECTED) return;
  float lat, lon;
  bool querPrevisao, querEt0;
  {
    Trava t;
    lat = ajustes.latitude;
    lon = ajustes.longitude;
    querPrevisao = previsaoAtiva();
    querEt0 = ajustes.et0Internet && !isnan(lat) && !isnan(lon);
  }
  // Uma consulta por vez.
  if (querEt0 && (forcarEt0 || proximaEt0Ms == 0 || static_cast<int32_t>(agora - proximaEt0Ms) >= 0)) {
    forcarEt0 = false;
    proximaEt0Ms = agora + (buscarEt0(lat, lon) ? INTERVALO_ET0_MS : ESPERA_FALHA_MS);
    return;
  }
  if (!querPrevisao) return;
  if (!forcar && proximaMs != 0 && static_cast<int32_t>(agora - proximaMs) < 0) return;
  forcar = false;

  char url[320];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=wind_speed_10m,wind_gusts_10m"
           "&hourly=wind_speed_10m,wind_gusts_10m,precipitation,precipitation_probability"
           "&wind_speed_unit=ms&timezone=GMT&forecast_hours=%u",
           static_cast<double>(lat), static_cast<double>(lon), HORAS);

  String corpo;
  int codigo = baixar(url, corpo);

  JsonDocument doc;
  bool ok = codigo == 200 && deserializeJson(doc, corpo) == DeserializationError::Ok && doc["hourly"].is<JsonObject>();
  Trava t;
  if (!ok) {
    if (codigo == 200) snprintf(erro, sizeof(erro), "resposta inesperada");
    else snprintf(erro, sizeof(erro), "sem resposta (codigo %d)", codigo);
    proximaMs = agora + ESPERA_FALHA_MS;
    return;
  }
  ventoAgora = numero(doc["current"]["wind_speed_10m"]);
  rajadaAgora = numero(doc["current"]["wind_gusts_10m"]);
  JsonArrayConst v = doc["hourly"]["wind_speed_10m"], g = doc["hourly"]["wind_gusts_10m"];
  JsonArrayConst c = doc["hourly"]["precipitation"], p = doc["hourly"]["precipitation_probability"];
  nHoras = 0;
  for (uint8_t h = 0; h < HORAS && h < v.size(); h++) {
    ventoH[h] = numero(v[h]);
    rajadaH[h] = numero(g[h]);
    chuvaH[h] = numero(c[h]);
    probH[h] = numero(p[h]);
    nHoras++;
  }
  temDados = true;
  atualizadaMs = agora;
  proximaMs = agora + INTERVALO_MS;
  erro[0] = 0;
}

float previsaoVentoMs(bool rajada) {
  if (!recente()) return NAN;
  return rajada ? rajadaAgora : ventoAgora;
}

void previsaoVentoHoras(PrevisaoVento& saida, bool rajada) {
  saida.n = 0;
  if (!recente()) return;
  for (uint8_t h = 0; h < nHoras && h < HORAS_PREVISAO_VENTO; h++) saida.ms[saida.n++] = rajada ? rajadaH[h] : ventoH[h];
}

float previsaoChuvaMm(uint8_t horas, uint8_t probMinPct) {
  if (!recente()) return NAN;
  float total = 0;
  for (uint8_t h = 0; h < nHoras && h < horas; h++) {
    if (isnan(chuvaH[h])) continue;
    if (!isnan(probH[h]) && probH[h] < probMinPct) continue;  // sem a chance informada, conta
    total += chuvaH[h];
  }
  return total;
}

int previsaoIdadeMin() { return temDados ? static_cast<int>((millis() - atualizadaMs) / 60000UL) : -1; }
const char* previsaoErro() { return erro; }

}  // namespace sabia
