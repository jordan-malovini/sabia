// SABIÁ - anemômetro de conchas no GPIO 13 (um reed que fecha a cada volta).
//
// Fica pronto no firmware: ligue os dois fios do anemômetro no GPIO 13 e no
// GND, marque "Anemômetro" nos Ajustes e informe o fator do modelo (m/s para
// cada pulso por segundo; 0,667 é o comum: 2,4 km/h por Hz). Ligado, ele
// substitui o vento da previsão na espera da aspersão.
//
//   vento médio = média dos últimos 2 min
//   rajada      = maior média de 3 s nos últimos 10 min

#include <Arduino.h>

#include "pinos.h"
#include "sistema.h"

namespace sabia {

constexpr uint16_t SEGUNDOS = 600;            // 10 min de histórico, segundo a segundo
constexpr uint16_t MEDIA_S = 120, RAJADA_S = 3;
constexpr uint32_t REPIQUE_US = 5000;         // pulsos mais próximos que isso são repique do reed

static volatile uint32_t pulsos = 0;
static volatile uint32_t ultimoPulsoUs = 0;
static bool ligado = false;
static uint16_t porSegundo[SEGUNDOS];
static uint16_t indice = 0, preenchidos = 0;
static uint32_t ultimoSegundoMs = 0, contagemAnterior = 0;

static void IRAM_ATTR isrAnemometro() {
  uint32_t t = micros();
  if (t - ultimoPulsoUs < REPIQUE_US) return;
  ultimoPulsoUs = t;
  pulsos++;
}

void anemometroTick(uint32_t agoraMs) {
  if (ajustes.anemometroAtivo != ligado) {
    ligado = ajustes.anemometroAtivo;
    if (ligado) {
      pinMode(PINO_ANEMOMETRO, INPUT_PULLUP);
      attachInterrupt(digitalPinToInterrupt(PINO_ANEMOMETRO), isrAnemometro, FALLING);
      indice = preenchidos = 0;
      contagemAnterior = pulsos;
      ultimoSegundoMs = agoraMs;
    } else {
      detachInterrupt(digitalPinToInterrupt(PINO_ANEMOMETRO));
    }
  }
  if (!ligado) return;
  if (agoraMs - ultimoSegundoMs > 5000) ultimoSegundoMs = agoraMs - 1000;  // o loop atrasou: não inventa segundos
  while (agoraMs - ultimoSegundoMs >= 1000) {
    ultimoSegundoMs += 1000;
    uint32_t agoraPulsos = pulsos;
    uint32_t n = agoraPulsos - contagemAnterior;
    contagemAnterior = agoraPulsos;
    porSegundo[indice] = static_cast<uint16_t>(n > 65535 ? 65535 : n);
    indice = (indice + 1) % SEGUNDOS;
    if (preenchidos < SEGUNDOS) preenchidos++;
  }
}

// Pulsos no segundo de `atras` segundos atrás (0 = o último completo).
static uint16_t segundo(uint16_t atras) { return porSegundo[(indice + SEGUNDOS - 1 - atras) % SEGUNDOS]; }

float anemometroMediaMs() {
  if (!ligado || preenchidos < 10) return NAN;
  uint16_t n = preenchidos < MEDIA_S ? preenchidos : MEDIA_S;
  uint32_t soma = 0;
  for (uint16_t i = 0; i < n; i++) soma += segundo(i);
  return static_cast<float>(soma) / n * ajustes.anemometroMsPorHz;
}

float anemometroRajadaMs() {
  if (!ligado || preenchidos < 10) return NAN;
  uint32_t maior = 0;
  for (uint16_t i = 0; i + RAJADA_S <= preenchidos; i++) {
    uint32_t soma = 0;
    for (uint16_t k = 0; k < RAJADA_S; k++) soma += segundo(i + k);
    if (soma > maior) maior = soma;
  }
  return static_cast<float>(maior) / RAJADA_S * ajustes.anemometroMsPorHz;
}

}  // namespace sabia
