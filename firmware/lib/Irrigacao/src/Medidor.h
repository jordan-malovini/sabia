// SABIÁ - quanto cada setor ficou regando, para o registro e o balanço hídrico.
//
// Lógica pura: recebe a cada volta o setor aberto e se a rega está pausada.
// O tempo pausado (bomba desligada) não conta como água aplicada.

#pragma once

#include <stdint.h>

namespace sabia {

class MedidorRega {
 public:
  // Chamar a cada volta, depois do tick do controlador. Devolve true quando um
  // setor acabou de fechar, com o número dele e os segundos que regou.
  bool tick(uint8_t setorAtivo, bool pausado, uint32_t agoraMs, uint8_t& setor, uint32_t& segundos) {
    if (pausado_) pausadoMs_ += agoraMs - ultimoMs_;
    ultimoMs_ = agoraMs;
    pausado_ = pausado;
    if (setorAtivo == setor_) return false;
    bool fechou = setor_ != 0;
    if (fechou) {
      setor = setor_;
      segundos = (agoraMs - inicioMs_ - pausadoMs_) / 1000UL;
    }
    setor_ = setorAtivo;
    inicioMs_ = agoraMs;
    pausadoMs_ = 0;
    return fechou;
  }

 private:
  uint8_t setor_ = 0;
  bool pausado_ = false;
  uint32_t inicioMs_ = 0, ultimoMs_ = 0, pausadoMs_ = 0;
};

}  // namespace sabia
