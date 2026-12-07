#include "Vento.h"

namespace sabia {

bool DecisaoVento::tick(uint32_t agoraMs, float ventoMs, const PrevisaoVento& previsao, bool temAspersaoNaFila,
                        const ConfigVento& c) {
  if (!c.ativo) {
    fase_ = FaseVento::Livre;
    forte_ = false;
    return false;
  }
  // Com folga: entra em "forte" acima do limite e só sai abaixo de limite - folga.
  if (isnan(ventoMs)) forte_ = false;
  else forte_ = forte_ ? ventoMs > c.limiteMs - c.folgaMs : ventoMs > c.limiteMs;

  if (!temAspersaoNaFila) {
    fase_ = FaseVento::Livre;
    return forte_;  // o próximo setor de aspersão que chegar já encontra a decisão
  }

  switch (fase_) {
    case FaseVento::Livre:
      if (!forte_) return false;
      fase_ = FaseVento::Esperando;
      inicioMs_ = agoraMs;
      ateMs_ = agoraMs + static_cast<uint32_t>(c.esperaMaxMin) * 60000UL;
      return true;

    case FaseVento::Esperando: {
      if (!forte_) {
        fase_ = FaseVento::Livre;
        return false;
      }
      if (agoraMs - inicioMs_ < static_cast<uint32_t>(c.esperaMaxMin) * 60000UL) return true;
      // Tempo máximo: a previsão decide. Procura a primeira hora com vento fraco.
      uint8_t horaQueda = 0;
      for (uint8_t h = 1; h < previsao.n; h++) {
        if (!isnan(previsao.ms[h]) && previsao.ms[h] <= c.limiteMs - c.folgaMs) {
          horaQueda = h;
          break;
        }
      }
      if (horaQueda == 0) {
        fase_ = FaseVento::Liberado;  // sem queda prevista (ou sem previsão): rega já
        return false;
      }
      uint32_t esperaMin = static_cast<uint32_t>(horaQueda) * 60UL;
      if (esperaMin > c.esperaExtraMaxMin) esperaMin = c.esperaExtraMaxMin;
      fase_ = FaseVento::AguardandoQueda;
      inicioMs_ = agoraMs;
      ateMs_ = agoraMs + esperaMin * 60000UL;
      return true;
    }

    case FaseVento::AguardandoQueda:
      if (!forte_) {
        fase_ = FaseVento::Livre;
        return false;
      }
      if (static_cast<int32_t>(agoraMs - ateMs_) >= 0) {
        fase_ = FaseVento::Liberado;  // chegou a hora prevista: rega mesmo assim
        return false;
      }
      return true;

    case FaseVento::Liberado:
      return false;
  }
  return false;
}

uint32_t DecisaoVento::restanteMin(uint32_t agoraMs) const {
  if (fase_ != FaseVento::Esperando && fase_ != FaseVento::AguardandoQueda) return 0;
  int32_t falta = static_cast<int32_t>(ateMs_ - agoraMs);
  return falta <= 0 ? 0 : (static_cast<uint32_t>(falta) + 59999UL) / 60000UL;
}

const char* nomeFaseVento(FaseVento fase) {
  switch (fase) {
    case FaseVento::Livre: return "livre";
    case FaseVento::Esperando: return "esperando";
    case FaseVento::AguardandoQueda: return "aguardando a queda prevista";
    case FaseVento::Liberado: return "liberado";
  }
  return "?";
}

}  // namespace sabia
