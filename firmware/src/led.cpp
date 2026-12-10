// SABIÁ - LED RGB da placa como indicador de estado.
//
//   azul por 1 min           enviando ao Drive
//   azul/vermelho            o último envio falhou
//   vermelho                 relógio (RTC) não encontrado
//   vermelho/amarelo         bateria do relógio fraca ou faltando, ou RTC sumiu e a hora vem da internet
//   amarelo                  sem cartão SD, ou falha ao gravar
//   roxo                     sensor de clima não encontrado
//   branco                   sensor de luz não encontrado
//   ciano                    sem o Wi-Fi da casa
//   verde contínuo           regando
//   piscada verde a cada 1 min   tudo certo
//
// Com problemas, cada um pisca por 10 s, em ciclo (a rega entra no ciclo).
// Relés, tela, pluviômetro e encoder não têm como ser conferidos.

#include <Arduino.h>
#include <WiFi.h>

#include "pinos.h"
#include "sistema.h"

namespace sabia {

constexpr uint8_t B = 30;  // brilho (0 a 255)
constexpr uint32_t PARTIDA_MS = 30000;  // tempo para o Wi-Fi conectar antes de avisar

struct Cor { uint8_t r, g, b; };
constexpr Cor APAGADO{0, 0, 0}, VERMELHO{B, 0, 0}, VERDE{0, B, 0}, AZUL{0, 0, B},
    AMARELO{B, B * 2 / 3, 0}, ROXO{B * 2 / 3, 0, B}, BRANCO{B, B, B}, CIANO{0, B, B};

enum class Aviso : uint8_t { Drive, Relogio, Bateria, Cartao, Clima, Luz, Wifi, Rega };

static void mostrar(Cor c) {
  static Cor atual{1, 1, 1};
  if (c.r == atual.r && c.g == atual.g && c.b == atual.b) return;
  atual = c;
  neopixelWrite(PINO_LED_RGB, c.r, c.g, c.b);
}

void ledTick(uint32_t agoraMs, bool regando) {
  if (driveEnvioRecente(agoraMs)) { mostrar(AZUL); return; }

  Aviso lista[8];
  uint8_t n = 0;
  if (driveFalhou()) lista[n++] = Aviso::Drive;
  if (!temRelogio() && !horaDaInternet()) lista[n++] = Aviso::Relogio;
  else if (!temRelogio() || relogioPerdeuHora()) lista[n++] = Aviso::Bateria;  // sem RTC, na hora da internet
  if (!registroNoCartao() || !registroTemArmazenamento()) lista[n++] = Aviso::Cartao;
  if (sensoresNomeClima() == nullptr) lista[n++] = Aviso::Clima;
  if (!sensoresTemLuz()) lista[n++] = Aviso::Luz;
  if (agoraMs > PARTIDA_MS && WiFi.status() != WL_CONNECTED) lista[n++] = Aviso::Wifi;

  if (n == 0) {
    if (regando) mostrar(VERDE);
    else mostrar(agoraMs % 60000UL < 300 ? VERDE : APAGADO);
    return;
  }
  if (regando) lista[n++] = Aviso::Rega;

  Aviso aviso = lista[(agoraMs / 10000UL) % n];
  bool aceso = agoraMs % 1000UL < 500;
  switch (aviso) {
    case Aviso::Drive: mostrar(aceso ? AZUL : VERMELHO); break;
    case Aviso::Relogio: mostrar(aceso ? VERMELHO : APAGADO); break;
    case Aviso::Bateria: mostrar(aceso ? VERMELHO : AMARELO); break;
    case Aviso::Cartao: mostrar(aceso ? AMARELO : APAGADO); break;
    case Aviso::Clima: mostrar(aceso ? ROXO : APAGADO); break;
    case Aviso::Luz: mostrar(aceso ? BRANCO : APAGADO); break;
    case Aviso::Wifi: mostrar(aceso ? CIANO : APAGADO); break;
    case Aviso::Rega: mostrar(VERDE); break;
  }
}

}  // namespace sabia
