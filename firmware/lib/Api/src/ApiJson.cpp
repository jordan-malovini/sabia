#include "ApiJson.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace sabia {

Ajustes::Ajustes() : latitude(NAN), longitude(NAN) {}

static const char* const MODOS[] = {"semana", "impares", "pares", "intervalo"};
static char erro_[112];

static bool inteiro(JsonVariantConst v, long minimo, long maximo, long& valor) {
  if (!v.is<long>()) return false;
  valor = v.as<long>();
  return valor >= minimo && valor <= maximo;
}

static bool decimal(JsonVariantConst v, float minimo, float maximo) {
  if (!v.is<float>()) return false;
  float valor = v.as<float>();
  return valor >= minimo && valor <= maximo;
}

static bool texto(JsonVariantConst v, size_t minimo, size_t maximo) {
  if (!v.is<const char*>()) return false;
  size_t n = strlen(v.as<const char*>());
  return n >= minimo && n <= maximo;
}

static bool doisDigitos(const char* t, int& valor) {
  if (t[0] < '0' || t[0] > '9' || t[1] < '0' || t[1] > '9') return false;
  valor = (t[0] - '0') * 10 + (t[1] - '0');
  return true;
}

bool horaDeTexto(const char* t, uint16_t& minutoDoDia) {
  int h = 0, m = 0;
  if (t == nullptr || strlen(t) != 5 || t[2] != ':') return false;
  if (!doisDigitos(t, h) || !doisDigitos(t + 3, m) || h > 23 || m > 59) return false;
  minutoDoDia = static_cast<uint16_t>(h * 60 + m);
  return true;
}

void textoDeHora(uint16_t minutoDoDia, char saida[6]) {
  snprintf(saida, 6, "%02u:%02u", static_cast<unsigned>(minutoDoDia / 60 % 24), static_cast<unsigned>(minutoDoDia % 60));
}

static bool bissexto(unsigned ano) { return (ano % 4 == 0 && ano % 100 != 0) || ano % 400 == 0; }
static unsigned diasNoMes(unsigned ano, unsigned mes) {
  static const uint8_t DIAS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return mes == 2 && bissexto(ano) ? 29 : DIAS[mes - 1];
}

uint8_t lerEt0OpenMeteo(JsonVariantConst resposta, Et0Internet& saida) {
  JsonArrayConst datas = resposta["daily"]["time"], valores = resposta["daily"]["et0_fao_evapotranspiration"];
  uint8_t n = 0;
  for (size_t i = 0; i < datas.size() && i < valores.size() && n < Et0Internet::DIAS; i++) {
    uint32_t dia = 0;
    if (!valores[i].is<float>() || !diasDeData(datas[i] | "", dia)) continue;
    saida.guardar(dia, valores[i].as<float>());
    if (!isnan(saida.obter(dia))) n++;
  }
  return n;
}

bool diasDeData(const char* t, uint32_t& dias) {
  if (t == nullptr || strlen(t) != 10 || t[4] != '-' || t[7] != '-') return false;
  int seculo = 0, anoCurto = 0, mes = 0, dia = 0;
  if (!doisDigitos(t, seculo) || !doisDigitos(t + 2, anoCurto) || !doisDigitos(t + 5, mes) || !doisDigitos(t + 8, dia)) return false;
  unsigned ano = static_cast<unsigned>(seculo * 100 + anoCurto);
  if (ano < 2000 || ano > 2099 || mes < 1 || mes > 12 || dia < 1 || static_cast<unsigned>(dia) > diasNoMes(ano, mes)) return false;
  dias = diasDesde2000(static_cast<uint16_t>(ano), static_cast<uint8_t>(mes), static_cast<uint8_t>(dia));
  return true;
}

void dataDeDias(uint32_t dias, char saida[11]) {
  unsigned ano = 2000, mes = 1;
  while (ano < 2099 && dias >= (bissexto(ano) ? 366u : 365u)) {
    dias -= bissexto(ano) ? 366 : 365;
    ano++;
  }
  while (mes < 12 && dias >= diasNoMes(ano, mes)) {
    dias -= diasNoMes(ano, mes);
    mes++;
  }
  unsigned dia = dias + 1 > 31 ? 31 : dias + 1;
  snprintf(saida, 11, "%04u-%02u-%02u", ano, mes, dia);
}

// ---------------------------------------------------------------------------
// Programas
// ---------------------------------------------------------------------------
void programaParaJson(const Programa& p, JsonObject o) {
  o["ativo"] = p.ativo;
  JsonArray inicios = o["inicios"].to<JsonArray>();
  for (uint16_t ini : p.inicios) {
    if (ini == SEM_HORARIO || ini >= 1440) {
      inicios.add(static_cast<const char*>(nullptr));
    } else {
      char hora[6];
      textoDeHora(ini, hora);
      inicios.add(hora);
    }
  }
  uint8_t modo = static_cast<uint8_t>(p.modo);
  o["modo"] = MODOS[modo < 4 ? modo : 0];
  JsonArray dias = o["dias"].to<JsonArray>();
  for (uint8_t d = 0; d < 7; d++) dias.add((p.diasSemana >> d) & 1);
  o["intervaloDias"] = p.intervaloDias < 1 ? 1 : p.intervaloDias;
  if (p.modo == ModoDias::Intervalo) {
    char data[11];
    dataDeDias(p.diaReferencia, data);
    o["inicioIntervalo"] = data;
  } else {
    o["inicioIntervalo"] = static_cast<const char*>(nullptr);
  }
  JsonArray minutos = o["minutos"].to<JsonArray>();
  for (uint16_t m : p.minutosSetor) minutos.add(m);
  o["ajustePct"] = p.ajustePct;
}

const char* programaDeJson(JsonVariantConst e, Programa& p) {
  Programa t = p;
  long n = 0;

  if (!e["ativo"].is<bool>()) return "falta dizer se o programa está ligado";
  t.ativo = e["ativo"].as<bool>();

  JsonArrayConst inicios = e["inicios"].as<JsonArrayConst>();
  if (inicios.size() != INICIOS_POR_PROGRAMA) return "os horários de início devem ser 4";
  for (uint8_t k = 0; k < INICIOS_POR_PROGRAMA; k++) {
    JsonVariantConst v = inicios[k];
    if (v.isNull()) t.inicios[k] = SEM_HORARIO;
    else if (!horaDeTexto(v.as<const char*>(), t.inicios[k])) return "horário de início inválido";
  }

  const char* modo = e["modo"].as<const char*>();
  int indiceModo = -1;
  for (int k = 0; k < 4; k++) if (modo != nullptr && strcmp(modo, MODOS[k]) == 0) indiceModo = k;
  if (indiceModo < 0) return "modo de dias inválido";
  t.modo = static_cast<ModoDias>(indiceModo);

  JsonArrayConst dias = e["dias"].as<JsonArrayConst>();
  if (dias.size() != 7) return "os dias da semana devem ser 7";
  t.diasSemana = 0;
  for (uint8_t d = 0; d < 7; d++) if (dias[d].as<bool>()) t.diasSemana |= static_cast<uint8_t>(1 << d);

  if (!inteiro(e["intervaloDias"], 1, 30, n)) return "o intervalo deve ser de 1 a 30 dias";
  t.intervaloDias = static_cast<uint8_t>(n);
  JsonVariantConst inicioIntervalo = e["inicioIntervalo"];
  if (!inicioIntervalo.isNull() && !diasDeData(inicioIntervalo.as<const char*>(), t.diaReferencia))
    return "data de início do intervalo inválida";

  JsonArrayConst minutos = e["minutos"].as<JsonArrayConst>();
  if (minutos.size() != NUM_SETORES) return "os tempos devem ser 8, um por setor";
  for (uint8_t s = 0; s < NUM_SETORES; s++) {
    if (!inteiro(minutos[s], 0, MINUTOS_MAX_SETOR, n)) return "tempo de setor fora da faixa (0 a 180 min)";
    t.minutosSetor[s] = static_cast<uint16_t>(n);
  }

  if (!inteiro(e["ajustePct"], AJUSTE_MIN, AJUSTE_MAX, n)) return "o ajuste deve ser de 5 a 200 %";
  t.ajustePct = static_cast<uint8_t>(n);

  p = t;
  return nullptr;
}

// ---------------------------------------------------------------------------
// Configuração
// ---------------------------------------------------------------------------
int16_t fusoParaMinutos(const char* fuso) {
  struct Par { const char* nome; int16_t minutos; };
  static const Par FUSOS[] = {
      {"America/Noronha", -120},     {"America/Sao_Paulo", -180},   {"America/Bahia", -180},
      {"America/Fortaleza", -180},   {"America/Recife", -180},      {"America/Belem", -180},
      {"America/Maceio", -180},      {"America/Araguaina", -180},   {"America/Santarem", -180},
      {"America/Manaus", -240},      {"America/Cuiaba", -240},      {"America/Campo_Grande", -240},
      {"America/Porto_Velho", -240}, {"America/Boa_Vista", -240},   {"America/Rio_Branco", -300},
      {"America/Eirunepe", -300},
  };
  if (fuso != nullptr) {
    for (const Par& p : FUSOS) if (strcmp(fuso, p.nome) == 0) return p.minutos;
  }
  return -180;
}

void configPadrao(JsonDocument& doc) {
  doc.clear();
  doc["balancoHidrico"] = false;  // só depois de informar a latitude e medir a taxa de cada setor
  doc["adiarPorChuva"] = true;
  doc["chuvaAdiarMm"] = 5;

  JsonObject retomada = doc["retomada"].to<JsonObject>();
  retomada["ativa"] = true;
  retomada["esperaMin"] = 10;
  retomada["limiteMin"] = 120;
  retomada["recuperar"] = true;
  retomada["recuperarMin"] = 180;

  JsonObject bomba = doc["bomba"].to<JsonObject>();
  bomba["usar"] = true;
  bomba["atrasoLigarS"] = 2;
  bomba["atrasoFecharS"] = 1;
  bomba["sobreposicaoS"] = 2;
  bomba["pausaEntreSetoresS"] = 3;
  bomba["pausaMaxMin"] = 60;

  JsonArray setores = doc["setores"].to<JsonArray>();
  for (uint8_t i = 1; i <= NUM_SETORES; i++) {
    JsonObject s = setores.add<JsonObject>();
    char nome[12];
    snprintf(nome, sizeof(nome), "Setor %u", i);
    s["nome"] = nome;
    s["ativo"] = true;
    s["tipo"] = "gotejo";
    s["duracaoMin"] = 25;
    s["kc"] = 1.0;
    s["taxaMmH"] = 2.5;
    s["eficienciaPct"] = 90;
    s["deficitMinMm"] = 3;
    s["tempoMaxMin"] = 60;
    JsonArray janela = s["janela"].to<JsonArray>();
    janela.add("00:00");
    janela.add("23:59");
    s["fator"] = 1.0;
  }

  JsonObject estacao = doc["estacao"].to<JsonObject>();
  estacao["mmPorBasculada"] = 0.2;
  estacao["chuvaEfetivaMinMm"] = 2;
  estacao["capacidadeSoloMm"] = 40;
  estacao["et0"] = "internet";
  estacao["latitude"] = static_cast<const char*>(nullptr);
  estacao["longitude"] = static_cast<const char*>(nullptr);
  estacao["ajusteTempC"] = 0;
  estacao["climaIntervaloMin"] = 10;

  JsonObject previsao = doc["previsao"].to<JsonObject>();
  JsonObject vento = previsao["vento"].to<JsonObject>();
  vento["ativo"] = false;
  vento["limiteMs"] = 4.0;
  vento["usarRajada"] = false;
  vento["esperaMaxMin"] = 120;
  vento["esperaExtraMaxMin"] = 180;
  JsonObject chuvaPrev = previsao["chuva"].to<JsonObject>();
  chuvaPrev["ativo"] = false;
  chuvaPrev["mm"] = 5.0;
  chuvaPrev["horas"] = 12;
  chuvaPrev["probPct"] = 70;

  JsonObject anemometro = doc["anemometro"].to<JsonObject>();
  anemometro["ativo"] = false;
  anemometro["msPorHz"] = 0.667;

  JsonObject relogio = doc["relogio"].to<JsonObject>();
  relogio["ntp"] = true;
  relogio["fuso"] = "America/Sao_Paulo";

  JsonObject rede = doc["rede"].to<JsonObject>();
  rede["wifiNome"] = "";
  rede["wifiSenha"] = "";
  rede["apNome"] = "SABIA";
  rede["apSenha"] = "";
  rede["apSempre"] = false;

  JsonObject registro = doc["registro"].to<JsonObject>();
  registro["drive"] = false;
  registro["driveUrl"] = "";
  registro["envioHoras"] = 24;
  registro["diasNoCartao"] = 7;
  registro["alertas"] = false;  // só depois de atualizar o script do Drive

  JsonObject display = doc["display"].to<JsonObject>();
  display["luzSegundos"] = 60;
  display["travarComandos"] = false;
  display["girar"] = false;
  display["logoEmRepouso"] = true;

  doc["seguranca"]["sessaoMin"] = 30;
}

void mesclar(JsonVariant destino, JsonVariantConst origem) {
  if (!origem.is<JsonObjectConst>() || !destino.is<JsonObject>()) {
    destino.set(origem);
    return;
  }
  for (JsonPairConst par : origem.as<JsonObjectConst>()) {
    JsonVariant alvo = destino[par.key()];  // sem vínculo se a chave ainda não existe
    if (alvo.is<JsonObject>() && par.value().is<JsonObjectConst>()) mesclar(alvo, par.value());
    else destino[par.key()].set(par.value());
  }
}

static const char* erroSetor(unsigned setor, const char* motivo) {
  snprintf(erro_, sizeof(erro_), "Setor %u: %s", setor, motivo);
  return erro_;
}

const char* validarConfig(JsonVariantConst c) {
  long n = 0;
  long tempoMax[NUM_SETORES] = {};

  JsonArrayConst setores = c["setores"].as<JsonArrayConst>();
  if (setores.size() != NUM_SETORES) return "A configuração deve ter 8 setores";
  for (uint8_t i = 0; i < NUM_SETORES; i++) {
    JsonVariantConst s = setores[i];
    long duracao = 0;
    if (!texto(s["nome"], 1, 60)) return erroSetor(i + 1, "nome vazio ou longo demais");
    if (!s["ativo"].is<bool>()) return erroSetor(i + 1, "falta dizer se está ativo");
    if (!inteiro(s["tempoMaxMin"], 1, 240, tempoMax[i])) return erroSetor(i + 1, "tempo máximo fora da faixa (1 a 240 min)");
    if (!inteiro(s["duracaoMin"], 1, 240, duracao)) return erroSetor(i + 1, "duração fora da faixa (1 a 240 min)");
    if (duracao > tempoMax[i]) return erroSetor(i + 1, "a duração passa do tempo máximo");
    if (!decimal(s["kc"], 0.1f, 2.0f)) return erroSetor(i + 1, "Kc fora da faixa (0,1 a 2)");
    if (!decimal(s["taxaMmH"], 0.1f, 100.0f)) return erroSetor(i + 1, "taxa de aplicação fora da faixa (0,1 a 100 mm/h)");
    if (!decimal(s["eficienciaPct"], 10.0f, 100.0f)) return erroSetor(i + 1, "eficiência fora da faixa (10 a 100 %)");
    if (!decimal(s["deficitMinMm"], 0.0f, 100.0f)) return erroSetor(i + 1, "déficit mínimo fora da faixa (0 a 100 mm)");
    if (!decimal(s["fator"], 0.1f, 3.0f)) return erroSetor(i + 1, "fator de ajuste fora da faixa (0,1 a 3)");
    uint16_t m = 0;
    JsonArrayConst janela = s["janela"].as<JsonArrayConst>();
    if (janela.size() != 2 || !horaDeTexto(janela[0].as<const char*>(), m) || !horaDeTexto(janela[1].as<const char*>(), m))
      return erroSetor(i + 1, "janela de horário inválida");
  }

  JsonArrayConst programas = c["programas"].as<JsonArrayConst>();
  if (programas.size() != NUM_PROGRAMAS) return "A configuração deve ter 3 programas";
  for (uint8_t i = 0; i < NUM_PROGRAMAS; i++) {
    Programa p;
    const char* motivo = programaDeJson(programas[i], p);
    if (motivo != nullptr) {
      snprintf(erro_, sizeof(erro_), "Programa %c: %s", 'A' + i, motivo);
      return erro_;
    }
    for (uint8_t s = 0; s < NUM_SETORES; s++) {
      if (p.minutosSetor[s] > tempoMax[s]) {
        snprintf(erro_, sizeof(erro_), "Programa %c: o setor %u passa do tempo máximo dele (%ld min)", 'A' + i, s + 1, tempoMax[s]);
        return erro_;
      }
    }
  }

  JsonVariantConst bomba = c["bomba"];
  if (!bomba["usar"].is<bool>()) return "Bomba: falta dizer se ela é usada";
  if (!inteiro(bomba["atrasoLigarS"], 0, 30, n)) return "Bomba: atraso para ligar fora da faixa (0 a 30 s)";
  if (!inteiro(bomba["atrasoFecharS"], 0, 30, n)) return "Bomba: atraso para fechar fora da faixa (0 a 30 s)";
  if (!inteiro(bomba["sobreposicaoS"], 0, 30, n)) return "Bomba: sobreposição fora da faixa (0 a 30 s)";
  if (!inteiro(bomba["pausaEntreSetoresS"], 0, 120, n)) return "Bomba: pausa fora da faixa (0 a 120 s)";
  if (!bomba["pausaMaxMin"].isNull() && !inteiro(bomba["pausaMaxMin"], 5, 240, n))
    return "Bomba: pausa máxima da rega fora da faixa (5 a 240 min)";

  JsonVariantConst retomada = c["retomada"];
  if (!retomada["ativa"].is<bool>()) return "Queda de energia: falta dizer se a retomada está ligada";
  if (!inteiro(retomada["esperaMin"], 1, 60, n)) return "Queda de energia: espera fora da faixa (1 a 60 min)";
  // Os dois prazos vão em minutos (a página mostra em horas); 0 = sem limite.
  if (!inteiro(retomada["limiteMin"], 0, 4320, n) || (n > 0 && n < 10)) return "Queda de energia: limite fora da faixa (0 a 72 h)";
  if (!retomada["recuperar"].isNull() && !retomada["recuperar"].is<bool>()) return "Queda de energia: falta dizer se faz a rega perdida";
  if (!retomada["recuperarMin"].isNull() && (!inteiro(retomada["recuperarMin"], 0, 1440, n) || (n > 0 && n < 10)))
    return "Queda de energia: prazo da rega perdida fora da faixa (0 a 24 h)";

  JsonVariantConst rede = c["rede"];
  if (!texto(rede["wifiNome"], 0, 32)) return "Rede: nome do Wi-Fi longo demais";
  if (!texto(rede["wifiSenha"], 0, 63)) return "Rede: senha do Wi-Fi longa demais";
  if (!texto(rede["apNome"], 1, 32)) return "Rede: o nome da rede própria deve ter de 1 a 32 caracteres";
  if (!texto(rede["apSenha"], 0, 63) || (strlen(rede["apSenha"].as<const char*>()) > 0 && strlen(rede["apSenha"].as<const char*>()) < 8))
    return "Rede: a senha da rede própria deve ter de 8 a 63 caracteres";
  if (!rede["apSempre"].is<bool>()) return "Rede: falta dizer se a rede própria fica sempre ligada";

  if (!c["balancoHidrico"].is<bool>() || !c["adiarPorChuva"].is<bool>()) return "Clima: falta dizer se o balanço e o adiamento por chuva estão ligados";
  if (!decimal(c["chuvaAdiarMm"], 0.0f, 100.0f)) return "Clima: chuva que adia a rega fora da faixa (0 a 100 mm)";

  JsonVariantConst estacao = c["estacao"];
  if (!decimal(estacao["mmPorBasculada"], 0.01f, 2.0f)) return "Estação: chuva por basculada fora da faixa (0,01 a 2 mm)";
  if (!decimal(estacao["chuvaEfetivaMinMm"], 0.0f, 20.0f)) return "Estação: chuva mínima fora da faixa (0 a 20 mm)";
  if (!decimal(estacao["capacidadeSoloMm"], 5.0f, 300.0f)) return "Estação: capacidade do solo fora da faixa (5 a 300 mm)";
  if (!estacao["latitude"].isNull() && !decimal(estacao["latitude"], -90.0f, 90.0f)) return "Estação: latitude fora da faixa (-90 a 90)";
  if (!estacao["longitude"].isNull() && !decimal(estacao["longitude"], -180.0f, 180.0f)) return "Estação: longitude fora da faixa (-180 a 180)";

  // Previsão e anemômetro: campos novos, conferidos só quando vêm.
  JsonVariantConst vento = c["previsao"]["vento"];
  if (!vento.isNull()) {
    if (!vento["ativo"].is<bool>() || !vento["usarRajada"].is<bool>()) return "Vento: falta dizer se está ligado e se usa a rajada";
    if (!decimal(vento["limiteMs"], 1.0f, 20.0f)) return "Vento: limite fora da faixa (1 a 20 m/s)";
    if (!inteiro(vento["esperaMaxMin"], 10, 600, n)) return "Vento: espera máxima fora da faixa (10 a 600 min)";
    if (!inteiro(vento["esperaExtraMaxMin"], 0, 720, n)) return "Vento: espera pela queda prevista fora da faixa (0 a 720 min)";
  }
  JsonVariantConst chuvaPrev = c["previsao"]["chuva"];
  if (!chuvaPrev.isNull()) {
    if (!chuvaPrev["ativo"].is<bool>()) return "Chuva prevista: falta dizer se está ligada";
    if (!decimal(chuvaPrev["mm"], 0.5f, 100.0f)) return "Chuva prevista: quantidade fora da faixa (0,5 a 100 mm)";
    if (!inteiro(chuvaPrev["horas"], 1, 48, n)) return "Chuva prevista: horas fora da faixa (1 a 48)";
    if (!inteiro(chuvaPrev["probPct"], 0, 100, n)) return "Chuva prevista: chance fora da faixa (0 a 100 %)";
  }
  JsonVariantConst anemometro = c["anemometro"];
  if (!anemometro.isNull()) {
    if (!anemometro["ativo"].is<bool>()) return "Anemômetro: falta dizer se está ligado";
    if (!decimal(anemometro["msPorHz"], 0.05f, 10.0f)) return "Anemômetro: fator fora da faixa (0,05 a 10 m/s por Hz)";
  }
  if (!decimal(estacao["ajusteTempC"], -10.0f, 10.0f)) return "Estação: correção da temperatura fora da faixa (-10 a 10)";
  if (!estacao["climaIntervaloMin"].isNull() && !intervaloClimaValido(estacao["climaIntervaloMin"] | 0L))
    return "Estação: intervalo do clima deve ser 10, 20, 30 ou 60 min";
  if (!estacao["et0"].isNull()) {
    const char* fonte = estacao["et0"] | "";
    if (strcmp(fonte, "internet") != 0 && strcmp(fonte, "sensor") != 0) return "Estação: a evaporação é \"internet\" ou \"sensor\"";
  }

  if (!c["relogio"]["ntp"].is<bool>()) return "Relógio: falta dizer se acerta pela internet";
  if (!texto(c["relogio"]["fuso"], 1, 40)) return "Relógio: fuso horário inválido";
  if (!inteiro(c["display"]["luzSegundos"], 0, 600, n)) return "Display: tempo da luz fora da faixa (0 a 600 s)";
  if (!c["display"]["travarComandos"].is<bool>()) return "Display: falta dizer se os comandos ficam travados";
  if (!c["display"]["girar"].isNull() && !c["display"]["girar"].is<bool>()) return "Display: girar deve ser sim ou não";
  if (!c["display"]["logoEmRepouso"].isNull() && !c["display"]["logoEmRepouso"].is<bool>()) return "Display: logo em repouso deve ser sim ou não";

  JsonVariantConst registro = c["registro"];
  if (!inteiro(registro["diasNoCartao"], 1, 60, n)) return "Registro: dias no cartão fora da faixa (1 a 60)";
  if (!decimal(registro["envioHoras"], 0.1f, 168.0f)) return "Registro: intervalo de envio fora da faixa (0,1 a 168 h)";
  if (!registro["drive"].is<bool>() || !texto(registro["driveUrl"], 0, TAMANHO_URL - 1)) return "Registro: endereço do Apps Script longo demais";
  if (registro["drive"].as<bool>() && strncmp(registro["driveUrl"].as<const char*>(), "https://", 8) != 0)
    return "Registro: para enviar ao Drive, informe o endereço do Apps Script (começa com https://)";
  if (!registro["alertas"].isNull() && !registro["alertas"].is<bool>()) return "Registro: falta dizer se o e-mail de alerta está ligado";
  if ((registro["alertas"] | false) && strncmp(registro["driveUrl"] | "", "https://", 8) != 0)
    return "Registro: o e-mail de alerta usa o Apps Script; informe o endereço dele";

  JsonVariantConst seguranca = c["seguranca"];
  if (!inteiro(seguranca["sessaoMin"], 5, 1440, n)) return "Segurança: tempo de sessão fora da faixa (5 a 1440 min)";
  if (!seguranca["novaSenha"].isNull() && !texto(seguranca["novaSenha"], SENHA_MIN, SENHA_MAX))
    return "Segurança: a nova senha deve ter de 6 a 64 caracteres";

  return nullptr;
}

void ocultarSegredos(JsonDocument& doc) {
  const char* url = doc["registro"]["driveUrl"] | "";
  if (url[0] == 0) return;
  doc["registro"]["driveUrl"] = "";
  doc["registro"]["driveUrlOculto"] = true;
}

void restaurarSegredos(JsonDocument& novo, JsonVariantConst antigo) {
  if (!(novo["registro"]["driveUrlOculto"] | false)) return;
  novo["registro"].remove("driveUrlOculto");
  const char* url = novo["registro"]["driveUrl"] | "";
  if (url[0] == 0) novo["registro"]["driveUrl"] = antigo["registro"]["driveUrl"] | "";
}

void lerAjustes(JsonVariantConst c, Ajustes& a) {
  a = Ajustes();
  JsonVariantConst bomba = c["bomba"];
  a.usarBomba = bomba["usar"] | true;
  a.controlador.atrasoBombaMs = (bomba["atrasoLigarS"] | 2UL) * 1000UL;
  a.controlador.atrasoFechamentoMs = (bomba["atrasoFecharS"] | 1UL) * 1000UL;
  a.controlador.sobreposicaoMs = (bomba["sobreposicaoS"] | 2UL) * 1000UL;
  a.controlador.pausaEntreSetoresMs = (bomba["pausaEntreSetoresS"] | 3UL) * 1000UL;
  a.controlador.pausaMaximaS = (bomba["pausaMaxMin"] | 60UL) * 60UL;

  uint32_t maior = 0;
  JsonArrayConst setores = c["setores"].as<JsonArrayConst>();
  for (uint8_t i = 0; i < NUM_SETORES; i++) {
    JsonVariantConst s = setores[i];
    uint32_t maxMin = s["tempoMaxMin"] | 60UL;
    if (maxMin < 1) maxMin = 1;
    if (maxMin > 240) maxMin = 240;
    uint32_t duracao = s["duracaoMin"] | 25UL;
    if (duracao < 1) duracao = 1;
    if (duracao > maxMin) duracao = maxMin;
    a.controlador.tempoMaximoSetorS[i] = maxMin * 60UL;
    a.controlador.setorDesativado[i] = !(s["ativo"] | true);
    a.controlador.aspersao[i] = strcmp(s["tipo"] | "gotejo", "aspersao") == 0;
    a.duracaoPadraoMin[i] = static_cast<uint16_t>(duracao);
    a.setores[i].kc = s["kc"] | 1.0f;
    a.setores[i].taxaMmH = s["taxaMmH"] | 2.5f;
    a.setores[i].eficiencia = (s["eficienciaPct"] | 90.0f) / 100.0f;
    a.setores[i].deficitMinMm = s["deficitMinMm"] | 3.0f;
    a.setores[i].fator = s["fator"] | 1.0f;
    a.janelaInicio[i] = 0;
    a.janelaFim[i] = 1439;
    uint16_t inicio = 0, fim = 0;
    if (horaDeTexto(s["janela"][0] | "", inicio) && horaDeTexto(s["janela"][1] | "", fim)) {
      a.janelaInicio[i] = inicio;
      a.janelaFim[i] = fim;
    }
    if (maxMin * 60UL > maior) maior = maxMin * 60UL;
  }
  a.controlador.tempoMaximoS = maior;

  JsonVariantConst retomada = c["retomada"];
  a.retomada.ativa = retomada["ativa"] | true;
  a.retomada.esperaS = (retomada["esperaMin"] | 10UL) * 60UL;
  a.retomada.limiteMin = retomada["limiteMin"] | 120UL;
  a.retomada.recuperar = retomada["recuperar"] | true;
  a.retomada.recuperarMin = retomada["recuperarMin"] | 180UL;

  a.sessaoMin = c["seguranca"]["sessaoMin"] | 30;
  a.mmPorBasculada = c["estacao"]["mmPorBasculada"] | 0.2f;
  if (a.mmPorBasculada < 0.01f || a.mmPorBasculada > 2.0f) a.mmPorBasculada = 0.2f;
  a.ajusteTempC = c["estacao"]["ajusteTempC"] | 0.0f;
  if (a.ajusteTempC < -10.0f || a.ajusteTempC > 10.0f) a.ajusteTempC = 0;
  long intervalo = c["estacao"]["climaIntervaloMin"] | 10L;
  a.climaIntervaloMin = static_cast<uint8_t>(intervaloClimaValido(intervalo) ? intervalo : 10);
  a.balancoHidrico = c["balancoHidrico"] | true;
  a.adiarPorChuva = c["adiarPorChuva"] | true;
  a.chuvaAdiarMm = c["chuvaAdiarMm"] | 5.0f;
  a.latitude = c["estacao"]["latitude"].is<float>() ? c["estacao"]["latitude"].as<float>() : NAN;
  a.longitude = c["estacao"]["longitude"].is<float>() ? c["estacao"]["longitude"].as<float>() : NAN;

  JsonVariantConst vento = c["previsao"]["vento"];
  a.vento.ativo = vento["ativo"] | false;
  a.vento.limiteMs = vento["limiteMs"] | 4.0f;
  a.vento.usarRajada = vento["usarRajada"] | false;
  a.vento.esperaMaxMin = static_cast<uint16_t>(vento["esperaMaxMin"] | 120);
  a.vento.esperaExtraMaxMin = static_cast<uint16_t>(vento["esperaExtraMaxMin"] | 180);
  JsonVariantConst chuvaPrev = c["previsao"]["chuva"];
  a.chuvaPrevistaAtiva = chuvaPrev["ativo"] | false;
  a.chuvaPrevistaMm = chuvaPrev["mm"] | 5.0f;
  a.chuvaPrevistaHoras = static_cast<uint8_t>(chuvaPrev["horas"] | 12);
  a.chuvaPrevistaProbPct = static_cast<uint8_t>(chuvaPrev["probPct"] | 70);
  a.anemometroAtivo = c["anemometro"]["ativo"] | false;
  a.anemometroMsPorHz = c["anemometro"]["msPorHz"] | 0.667f;
  if (a.anemometroMsPorHz < 0.05f || a.anemometroMsPorHz > 10.0f) a.anemometroMsPorHz = 0.667f;
  a.solo.capacidadeMm = c["estacao"]["capacidadeSoloMm"] | 40.0f;
  a.solo.chuvaEfetivaMinMm = c["estacao"]["chuvaEfetivaMinMm"] | 2.0f;
  a.ntp = c["relogio"]["ntp"] | true;
  a.fusoMin = fusoParaMinutos(c["relogio"]["fuso"] | "America/Sao_Paulo");
  long luz = c["display"]["luzSegundos"] | 60L;
  a.luzSegundos = static_cast<uint16_t>(luz < 0 ? 0 : (luz > 600 ? 600 : luz));
  a.travarComandos = c["display"]["travarComandos"] | false;
  a.girarTela = c["display"]["girar"] | false;
  a.logoEmRepouso = c["display"]["logoEmRepouso"] | true;
  a.drive = c["registro"]["drive"] | false;
  snprintf(a.driveUrl, sizeof(a.driveUrl), "%s", c["registro"]["driveUrl"] | "");
  a.alertas = c["registro"]["alertas"] | false;
  if (strncmp(a.driveUrl, "https://", 8) != 0) a.drive = a.alertas = false;
  a.et0Internet = strcmp(c["estacao"]["et0"] | "internet", "sensor") != 0;
  a.envioHoras = c["registro"]["envioHoras"] | 24.0f;
  if (a.envioHoras < 0.1f) a.envioHoras = 0.1f;
  a.diasNoCartao = c["registro"]["diasNoCartao"] | 7;
  if (a.diasNoCartao < 1) a.diasNoCartao = 1;
  if (a.diasNoCartao > 60) a.diasNoCartao = 60;
}

// ---------------------------------------------------------------------------
// Estado
// ---------------------------------------------------------------------------
static const char* nomeFase(Estado e) {
  switch (e) {
    case Estado::AbrindoValvula: return "abrindo";
    case Estado::Regando: return "regando";
    case Estado::Trocando: return "trocando";
    case Estado::FechandoValvula: return "fechando";
    case Estado::Pausa: return "pausa";
    case Estado::Pausado: return "pausado";
    case Estado::Ocioso: break;
  }
  return "parado";
}

void regaParaJson(JsonObject o, const Controlador& c, const Agenda& a, bool temHora, const Momento& agora) {
  if (c.setorAtivo() != 0) {
    JsonObject atual = o["atual"].to<JsonObject>();
    atual["setor"] = c.setorAtivo();
    atual["fase"] = nomeFase(c.estado());
    atual["restanteS"] = c.restanteS();
    atual["duracaoS"] = c.duracaoAtualS();
    atual["bomba"] = c.estado() == Estado::Regando || c.estado() == Estado::Trocando;
    if (c.pausaRestanteS() > 0) atual["paraEmS"] = c.pausaRestanteS();  // pausa esquecida para tudo
  } else {
    o["atual"] = static_cast<const char*>(nullptr);
  }

  JsonArray fila = o["fila"].to<JsonArray>();
  if (c.proximoSetor() != 0) {  // durante a troca, o próximo já saiu da fila
    JsonObject item = fila.add<JsonObject>();
    item["setor"] = c.proximoPedido().setor;
    item["duracaoS"] = c.proximoPedido().duracaoS;
  }
  for (size_t i = 0; i < c.tamanhoFila(); i++) {
    JsonObject item = fila.add<JsonObject>();
    item["setor"] = c.itemFila(i).setor;
    item["duracaoS"] = c.itemFila(i).duracaoS;
  }

  uint8_t programa = 0;
  uint16_t minutoDoDia = 0;
  uint32_t faltam = 0;
  if (temHora && a.proximoInicio(agora, programa, minutoDoDia, faltam)) {
    JsonObject proxima = o["proximaRega"].to<JsonObject>();
    char letra[2] = {static_cast<char>('A' + programa), 0};
    char hora[6];
    textoDeHora(minutoDoDia, hora);
    proxima["programa"] = letra;
    proxima["hora"] = hora;
    static const char* const DIAS[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "sáb"};
    uint32_t hoje = diasDesde2000(agora.ano, agora.mes, agora.dia);
    uint32_t dia = (minutoAbsoluto(agora) + faltam) / 1440UL;
    proxima["quando"] = dia == hoje ? "hoje" : dia == hoje + 1 ? "amanhã" : DIAS[diaDaSemana(dia)];
    proxima["faltamMin"] = faltam;
  } else {
    o["proximaRega"] = static_cast<const char*>(nullptr);
  }
  o["pausaChuvaDias"] = temHora ? a.diasSuspensos(agora) : 0;
  o["pausaVoltaEmDias"] = temHora ? a.diasAteVoltar(agora) : 0;

  // Rega cujo horário passou com a energia fora, esperando para começar.
  if (temHora && a.devendo() != 0) {
    JsonObject r = o["recuperacao"].to<JsonObject>();
    uint32_t inicio = a.devendoDesdeMin() % 1440UL;
    char hora[8];
    snprintf(hora, sizeof(hora), "%02u:%02u", static_cast<unsigned>(inicio / 60), static_cast<unsigned>(inicio % 60));
    r["hora"] = hora;  // char[]: o ArduinoJson copia o texto
    r["faltaMin"] = a.faltaParaRecuperarMin(agora);
  } else {
    o["recuperacao"] = static_cast<const char*>(nullptr);
  }
}

// ---------------------------------------------------------------------------
// Histórico
// ---------------------------------------------------------------------------
static void medida(JsonArray lista, float v) {
  if (isnan(v)) lista.add(static_cast<const char*>(nullptr));
  else lista.add(roundf(v * 10.0f) / 10.0f);
}

static void eventosParaJson(JsonObject o, const RegistroDia& hoje) {
  JsonArray eventos = o["eventos"].to<JsonArray>();
  for (uint8_t i = 0; i < hoje.totalEventos(); i++) {
    const Evento& e = hoje.eventoRecente(i);
    JsonArray par = eventos.add<JsonArray>();
    char hora[6];
    textoDeHora(e.minutoDoDia, hora);
    par.add(hora);
    par.add(e.texto);
  }
}

static void regasParaJson(JsonObject o, const uint32_t vezes[NUM_SETORES], const uint32_t minutos[NUM_SETORES],
                          const char* const nomes[NUM_SETORES]) {
  JsonArray regas = o["regas"].to<JsonArray>();
  for (uint8_t s = 0; s < NUM_SETORES; s++) {
    if (vezes[s] == 0) continue;
    JsonObject r = regas.add<JsonObject>();
    r["setor"] = s + 1;
    r["nome"] = nomes[s];
    r["vezes"] = vezes[s];
    r["minutos"] = minutos[s];
  }
}

bool intervaloClimaValido(long minutos) { return minutos == 10 || minutos == 20 || minutos == 30 || minutos == 60; }

void historicoHojeParaJson(JsonObject o, const RegistroDia& hoje, const char* const nomes[NUM_SETORES], uint8_t intervaloMin) {
  if (!intervaloClimaValido(intervaloMin)) intervaloMin = 60;
  JsonArray rotulos = o["rotulos"].to<JsonArray>();
  JsonArray chuva = o["chuvaMm"].to<JsonArray>();
  JsonArray temp = o["tempMaxC"].to<JsonArray>();
  JsonArray umid = o["umidadePct"].to<JsonArray>();
  JsonArray press = o["pressaoHpa"].to<JsonArray>();
  JsonArray luz = o["lux"].to<JsonArray>();
  JsonArray vento = o["ventoMs"].to<JsonArray>();
  JsonArray rajada = o["rajadaMs"].to<JsonArray>();
  if (intervaloMin == 60) {
    for (uint8_t h = 0; h < 24; h++) {
      char rotulo[5];
      snprintf(rotulo, sizeof(rotulo), "%uh", h);
      rotulos.add(rotulo);
      medida(chuva, hoje.chuvaHoraMm(h));
      medida(temp, hoje.tempHoraC(h));
      medida(umid, hoje.umidadeHoraPct(h));
      medida(press, hoje.pressaoHoraHpa(h));
      medida(luz, hoje.luxHora(h));
      medida(vento, hoje.ventoHoraMs(h));
      medida(rajada, hoje.rajadaHoraMs(h));
    }
  } else {
    // Um ponto por intervalo, juntando as fatias de 10 min dele.
    uint8_t passo = intervaloMin / MIN_POR_FATIA;
    for (uint8_t f0 = 0; f0 < FATIAS_DIA; f0 += passo) {
      char rotulo[6];
      uint16_t minuto = static_cast<uint16_t>(f0) * MIN_POR_FATIA;
      snprintf(rotulo, sizeof(rotulo), "%02u:%02u", minuto / 60, minuto % 60);
      rotulos.add(rotulo);
      float mm = 0, t = NAN, u = NAN, p = NAN, l = NAN, v = NAN, r = NAN;
      for (uint8_t f = f0; f < f0 + passo && f < FATIAS_DIA; f++) {
        mm += hoje.chuvaFatiaMm(f);
        float tf = hoje.tempMaxFatiaC(f);
        if (!isnan(tf) && (isnan(t) || tf > t)) t = tf;
        if (!isnan(hoje.umidadeFatiaPct(f))) u = hoje.umidadeFatiaPct(f);
        if (!isnan(hoje.pressaoFatiaHpa(f))) p = hoje.pressaoFatiaHpa(f);
        if (!isnan(hoje.luxFatia(f))) l = hoje.luxFatia(f);
        if (!isnan(hoje.ventoFatiaMs(f))) v = hoje.ventoFatiaMs(f);
        float rf = hoje.rajadaFatiaMs(f);
        if (!isnan(rf) && (isnan(r) || rf > r)) r = rf;
      }
      medida(chuva, mm);
      medida(temp, t);
      medida(umid, u);
      medida(press, p);
      medida(luz, l);
      medida(vento, v);
      medida(rajada, r);
    }
  }
  o["tempMinC"] = static_cast<const char*>(nullptr);
  o["et0Mm"] = static_cast<const char*>(nullptr);
  uint32_t vezes[NUM_SETORES], minutos[NUM_SETORES];
  for (uint8_t s = 0; s < NUM_SETORES; s++) {
    vezes[s] = hoje.vezes(s + 1);
    minutos[s] = (hoje.segundos(s + 1) + 30) / 60;
  }
  regasParaJson(o, vezes, minutos, nomes);
  eventosParaJson(o, hoje);
}

void historicoDiasParaJson(JsonObject o, uint16_t nDias, const ResumoDia* resumos, size_t nResumos, const RegistroDia& hoje,
                           float et0HojeMm, const char* const nomes[NUM_SETORES]) {
  static const char* const DIAS[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "sáb"};
  JsonArray rotulos = o["rotulos"].to<JsonArray>();
  JsonArray chuva = o["chuvaMm"].to<JsonArray>();
  JsonArray maxima = o["tempMaxC"].to<JsonArray>();
  JsonArray minima = o["tempMinC"].to<JsonArray>();
  JsonArray et0 = o["et0Mm"].to<JsonArray>();
  JsonArray umid = o["umidadePct"].to<JsonArray>();
  JsonArray press = o["pressaoHpa"].to<JsonArray>();
  JsonArray luz = o["lux"].to<JsonArray>();
  JsonArray vento = o["ventoMs"].to<JsonArray>();
  JsonArray rajada = o["rajadaMs"].to<JsonArray>();
  uint32_t vezes[NUM_SETORES] = {}, minutos[NUM_SETORES] = {};
  ResumoDia resumoHoje = hoje.resumo(et0HojeMm);
  if (nDias < 1) nDias = 1;

  for (uint16_t i = 0; i < nDias; i++) {
    uint32_t atras = static_cast<uint32_t>(nDias - 1 - i);
    uint32_t dia = hoje.dia() >= atras ? hoje.dia() - atras : 0;
    const ResumoDia* r = dia == hoje.dia() ? &resumoHoje : nullptr;
    for (size_t k = 0; r == nullptr && k < nResumos; k++) if (resumos[k].dia == dia) r = &resumos[k];

    if (nDias <= 7) {
      rotulos.add(DIAS[diaDaSemana(dia)]);
    } else {
      char rotulo[4];
      snprintf(rotulo, sizeof(rotulo), "%u", diaDoMes(dia));
      rotulos.add(rotulo);
    }
    if (r == nullptr) {  // dia sem registro
      medida(chuva, 0);
      medida(maxima, NAN);
      medida(minima, NAN);
      medida(et0, NAN);
      medida(umid, NAN);
      medida(press, NAN);
      medida(luz, NAN);
      medida(vento, NAN);
      medida(rajada, NAN);
      continue;
    }
    medida(chuva, r->chuvaMm);
    medida(maxima, r->tempMaxC);
    medida(minima, r->tempMinC);
    medida(et0, r->et0Mm);
    medida(umid, r->umidadePct);
    medida(press, r->pressaoHpa);
    medida(luz, r->luxMax);
    medida(vento, r->ventoMs);
    medida(rajada, r->rajadaMaxMs);
    for (uint8_t s = 0; s < NUM_SETORES; s++) {
      vezes[s] += r->vezes[s];
      minutos[s] += r->minutos[s];
    }
  }
  regasParaJson(o, vezes, minutos, nomes);
  eventosParaJson(o, hoje);
}

}  // namespace sabia
