// SABIÁ - sensores de clima no barramento I2C.
//
// BME280 (temperatura, umidade, pressão) ou BMP280 (temperatura e pressão,
// sem umidade), pelas bibliotecas da Adafruit, e VEML7700 (luz) direto pelo
// Wire, que são só dois registradores.
//
// Módulos como o HW-611 vêm com um ou outro chip, no endereço 0x76 ou 0x77
// (pino SDO). O firmware lê o ID do chip (registrador 0xD0) nos dois
// endereços e usa a biblioteca certa: 0x60 é BME280, 0x58 é BMP280.
// Sem sensor, a leitura fica vazia (NAN) e o resto do firmware segue normal;
// a presença é conferida de novo a cada minuto, para aceitar um sensor
// ligado depois.

#include <Adafruit_BME280.h>
#include <Adafruit_BMP280.h>
#include <Arduino.h>
#include <Wire.h>

#include "Filtro.h"
#include "pinos.h"
#include "sistema.h"

namespace sabia {

constexpr uint8_t ENDERECOS_CLIMA[] = {0x76, 0x77};
constexpr uint8_t ID_BME280 = 0x60;
constexpr uint8_t ID_BMP280 = 0x58;
constexpr uint8_t ENDERECO_VEML7700 = 0x10;
constexpr uint32_t INTERVALO_LEITURA_MS = 10000;
constexpr uint32_t INTERVALO_PROCURA_MS = 60000;

enum class ChipClima : uint8_t { Nenhum, Bme280, Bmp280 };

// Leituras que saltam mais do que o clima varia são descartadas (ver Filtro.h).
static FiltroSalto filtroTemp(1.5f, 1.5f), filtroUmid(8.0f, 5.0f), filtroPress(1.0f, 1.0f);
static bool pularPrimeira = false;  // a primeira medida depois de achar o sensor pode vir errada

static Adafruit_BME280 bme;
static Adafruit_BMP280 bmp(&Wire);
static ChipClima chip = ChipClima::Nenhum;
static uint8_t enderecoClima = 0;
static bool temBme = false, temVeml = false;  // temBme: há sensor de clima (BME ou BMP)
static Leitura ultima;
static uint32_t ultimaLeituraMs = 0, ultimaProcuraMs = 0;

static int lerIdChip(uint8_t endereco) {
  Wire.beginTransmission(endereco);
  Wire.write(0xD0);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(endereco, static_cast<uint8_t>(1)) != 1) return -1;
  return Wire.read();
}

static bool iniciarBme() {
  chip = ChipClima::Nenhum;
  for (uint8_t endereco : ENDERECOS_CLIMA) {
    int id = lerIdChip(endereco);
    // Modo de estação: uma medida por vez, sem filtro, para o sensor não se aquecer.
    if (id == ID_BME280 && bme.begin(endereco, &Wire)) {
      bme.setSampling(Adafruit_BME280::MODE_FORCED, Adafruit_BME280::SAMPLING_X1, Adafruit_BME280::SAMPLING_X1,
                      Adafruit_BME280::SAMPLING_X1, Adafruit_BME280::FILTER_OFF);
      chip = ChipClima::Bme280;
    } else if (id == ID_BMP280 && bmp.begin(endereco, ID_BMP280)) {
      bmp.setSampling(Adafruit_BMP280::MODE_FORCED, Adafruit_BMP280::SAMPLING_X1, Adafruit_BMP280::SAMPLING_X1,
                      Adafruit_BMP280::FILTER_OFF, Adafruit_BMP280::STANDBY_MS_1);
      chip = ChipClima::Bmp280;
    }
    if (chip != ChipClima::Nenhum) {
      enderecoClima = endereco;
      return true;
    }
  }
  return false;
}

static bool iniciarVeml() {
  // Registrador 0 (configuração): ganho 1/8, integração de 25 ms, ligado.
  Wire.beginTransmission(ENDERECO_VEML7700);
  Wire.write(0x00);
  Wire.write(0x00);
  Wire.write(0x13);
  return Wire.endTransmission() == 0;
}

static float lerVeml() {
  Wire.beginTransmission(ENDERECO_VEML7700);
  Wire.write(0x04);  // registrador da luz ambiente
  if (Wire.endTransmission(false) != 0) return NAN;
  if (Wire.requestFrom(ENDERECO_VEML7700, static_cast<uint8_t>(2)) != 2) return NAN;
  uint16_t bruto = Wire.read();
  bruto |= static_cast<uint16_t>(Wire.read()) << 8;
  return luxDoVeml7700(bruto);
}

static void procurar() {
  ultimaProcuraMs = millis();
  if (!temBme) {
    temBme = iniciarBme();
    if (temBme) {
      pularPrimeira = true;
      filtroTemp.reiniciar(); filtroUmid.reiniciar(); filtroPress.reiniciar();
    }
  }
  if (!temVeml) temVeml = iniciarVeml();
}

void sensoresVarrerI2c() {
  // Lista quem responde no barramento e o ID do chip em 0x76/0x77, para
  // diagnosticar ligações (RTC 0x68 e 0x57, BME/BMP 0x76 ou 0x77, VEML 0x10).
  Serial.printf("I2C (SDA %u, SCL %u):", PINO_SDA, PINO_SCL);
  int achados = 0;
  for (uint8_t endereco = 1; endereco < 127; endereco++) {
    Wire.beginTransmission(endereco);
    if (Wire.endTransmission() == 0) {
      Serial.printf(" 0x%02X", endereco);
      achados++;
    }
  }
  Serial.print(achados ? "\r\n" : " nada respondeu (confira VCC, GND, SDA e SCL)\r\n");
  for (uint8_t endereco : ENDERECOS_CLIMA) {
    int id = lerIdChip(endereco);
    if (id >= 0) Serial.printf("  ID do chip em 0x%02X: 0x%02X (0x60 = BME280, 0x58 = BMP280)\r\n", endereco, id);
  }
}

void sensoresIniciar() {
  sensoresVarrerI2c();
  procurar();
  if (temBme) Serial.printf("Sensores: %s em 0x%02X", sensoresNomeClima(), enderecoClima);
  else Serial.print("Sensores: BME280/BMP280 nao encontrado");
  Serial.printf(", VEML7700 %s\r\n", temVeml ? "ok" : "nao encontrado");
}

bool sensoresTick(uint32_t agoraMs) {
  if ((!temBme || !temVeml) && agoraMs - ultimaProcuraMs >= INTERVALO_PROCURA_MS) procurar();
  if (ultimaLeituraMs != 0 && agoraMs - ultimaLeituraMs < INTERVALO_LEITURA_MS) return false;
  ultimaLeituraMs = agoraMs == 0 ? 1 : agoraMs;

  Leitura l;
  bool mediu = false;
  float t = NAN, u = NAN, p = NAN;
  if (temBme && chip == ChipClima::Bme280 && bme.takeForcedMeasurement()) {
    t = bme.readTemperature(); u = bme.readHumidity(); p = bme.readPressure();
    mediu = true;
  } else if (temBme && chip == ChipClima::Bmp280 && bmp.takeForcedMeasurement()) {
    t = bmp.readTemperature(); p = bmp.readPressure();  // o BMP280 não mede umidade
    mediu = true;
  }
  if (temBme && !mediu) temBme = false;  // não respondeu: procura de novo depois
  if (mediu) {
    // Fora da faixa do sensor é falha de leitura, não clima.
    bool valida = !isnan(t) && t > -40 && t < 85;
    if (valida && pularPrimeira) {
      pularPrimeira = false;
    } else {
      if (valida) l.tempC = filtroTemp.filtrar(t + ajustes.ajusteTempC, agoraMs);
      if (!isnan(u) && u >= 0 && u <= 100) l.umidadePct = filtroUmid.filtrar(u, agoraMs);
      if (!isnan(p) && p > 30000 && p < 110000) l.pressaoHpa = filtroPress.filtrar(p / 100.0f, agoraMs);
    }
    if (!valida) temBme = false;  // parou de responder: procura de novo depois
  }
  if (temVeml) {
    l.lux = lerVeml();
    if (isnan(l.lux)) temVeml = false;
  }
  ultima = l;
  return true;
}

const Leitura& sensoresLeitura() { return ultima; }

bool sensoresTemLuz() { return temVeml; }

const char* sensoresNomeClima() {
  if (!temBme) return nullptr;
  return chip == ChipClima::Bme280 ? "BME280" : chip == ChipClima::Bmp280 ? "BMP280" : nullptr;
}

}  // namespace sabia
