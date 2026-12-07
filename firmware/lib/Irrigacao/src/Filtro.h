// SABIÁ - filtro de leituras impossíveis do sensor de clima.
//
// Lógica pura, sem Arduino. Uma leitura que salta mais do que o clima consegue
// variar no tempo desde a última aceita é descartada (fio mal encostado, sensor
// religando). Se o salto se repete em leituras seguidas, o valor novo é real
// (por exemplo, o sensor mudou de lugar) e passa a valer.

#pragma once

#include <math.h>
#include <stdint.h>

namespace sabia {

class FiltroSalto {
 public:
  // maxPorMin: variação máxima aceita por minuto; minimo: folga mínima, para
  // leituras muito próximas; repeticoes: saltos seguidos que confirmam o valor novo.
  FiltroSalto(float maxPorMin, float minimo, uint8_t repeticoes = 3)
      : maxPorMin_(maxPorMin), minimo_(minimo), repeticoes_(repeticoes) {}

  // Devolve o valor se ele for aceito, ou NAN se for descartado.
  float filtrar(float valor, uint32_t agoraMs) {
    if (isnan(valor)) return NAN;
    if (isnan(ultimo_) || agoraMs - ultimoMs_ > 30UL * 60UL * 1000UL) return aceitar(valor, agoraMs);
    float minutos = (agoraMs - ultimoMs_) / 60000.0f;
    float limite = maxPorMin_ * minutos;
    if (limite < minimo_) limite = minimo_;
    if (fabsf(valor - ultimo_) <= limite) return aceitar(valor, agoraMs);
    if (++saltos_ >= repeticoes_ && fabsf(valor - suspeito_) <= limite) return aceitar(valor, agoraMs);
    if (saltos_ == 1 || fabsf(valor - suspeito_) > limite) saltos_ = 1;
    suspeito_ = valor;
    descartadas_++;
    return NAN;
  }

  void reiniciar() { ultimo_ = NAN; saltos_ = 0; }
  uint32_t descartadas() const { return descartadas_; }

 private:
  float aceitar(float valor, uint32_t agoraMs) {
    ultimo_ = valor;
    ultimoMs_ = agoraMs;
    saltos_ = 0;
    return valor;
  }

  float maxPorMin_, minimo_;
  uint8_t repeticoes_;
  float ultimo_ = NAN, suspeito_ = NAN;
  uint32_t ultimoMs_ = 0, descartadas_ = 0;
  uint8_t saltos_ = 0;
};

}  // namespace sabia
