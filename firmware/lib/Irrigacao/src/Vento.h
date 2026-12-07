// SABIÁ - espera pelo vento na aspersão.
//
// Lógica pura, sem Arduino. Vento forte espalha a água da aspersão, então,
// nas regas automáticas, um setor de aspersão que chega na vez com vento forte
// vai para o fim da fila (o gotejo segue). Se só sobram setores de aspersão,
// o controlador espera o vento baixar, até `esperaMaxMin`. Passado esse tempo,
// a previsão decide:
//   - o vento vai cair: espera até a hora prevista para a queda (no máximo
//     `esperaExtraMaxMin`) e então rega, mesmo que ainda venteje;
//   - o vento vai continuar ou piorar: rega já.
// O vento só é conferido na partida de cada setor; uma rega começada não para.
// Sem leitura de vento (sem anemômetro e sem internet) nada é segurado.

#pragma once

#include <math.h>
#include <stdint.h>

namespace sabia {

constexpr uint8_t HORAS_PREVISAO_VENTO = 12;

struct ConfigVento {
  bool ativo = false;
  float limiteMs = 4.0f;            // acima disso a aspersão espera
  float folgaMs = 1.0f;             // para voltar, o vento tem de cair até limite - folga
  bool usarRajada = false;          // comparar a rajada em vez do vento médio
  uint16_t esperaMaxMin = 120;      // espera pelo vento antes de olhar a previsão
  uint16_t esperaExtraMaxMin = 180; // espera a mais quando a previsão diz que o vento cai
};

// Vento previsto hora a hora, a partir da hora atual (índice 0 = agora).
struct PrevisaoVento {
  uint8_t n = 0;
  float ms[HORAS_PREVISAO_VENTO] = {};
};

enum class FaseVento : uint8_t {
  Livre,            // sem vento forte (ou nada de aspersão esperando)
  Esperando,        // vento forte: aspersão esperando, até o tempo máximo
  AguardandoQueda,  // passou o tempo máximo e a previsão diz que o vento cai: espera até a queda
  Liberado,         // passou da espera: a aspersão rega mesmo com vento
};

class DecisaoVento {
 public:
  // Chamar sempre no loop. `temAspersaoNaFila`: algum setor de aspersão de rega
  // automática está na fila. Retorna true se a aspersão deve esperar agora.
  bool tick(uint32_t agoraMs, float ventoMs, const PrevisaoVento& previsao, bool temAspersaoNaFila, const ConfigVento& c);

  FaseVento fase() const { return fase_; }
  bool forte() const { return forte_; }
  // Minutos até a espera acabar (Esperando ou AguardandoQueda); 0 nas outras fases.
  uint32_t restanteMin(uint32_t agoraMs) const;

 private:
  FaseVento fase_ = FaseVento::Livre;
  bool forte_ = false;
  uint32_t inicioMs_ = 0, ateMs_ = 0;
};

const char* nomeFaseVento(FaseVento fase);

}  // namespace sabia
