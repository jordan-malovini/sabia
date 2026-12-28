#include "Controlador.h"

namespace sabia {

Controlador::Controlador(Saidas& saidas, const Config& config)
    : saidas_(saidas), config_(config) {}

void Controlador::iniciar() {
  saidas_.bomba(false);
  for (uint8_t s = 1; s <= NUM_SETORES; s++) saidas_.valvula(s, false);
  estado_ = Estado::Ocioso;
  atual_ = {0, 0, false, 0};
  proximo_ = {0, 0, false, 0};
  encerrar_ = pularProximo_ = abortar_ = pausaVencida_ = false;
  trocaNaHora_ = 0;
  regadoAntesS_ = 0;
  tamanho_ = 0;
}

Resultado Controlador::pedir(uint8_t setor, uint32_t duracaoS, bool automatico) {
  if (setor < 1 || setor > NUM_SETORES) return Resultado::SetorInvalido;
  if (config_.setorDesativado[setor - 1]) return Resultado::SetorDesativado;
  if (duracaoS == 0) return Resultado::DuracaoInvalida;
  if (duracaoS > maximoS(setor)) duracaoS = maximoS(setor);

  // Um setor que já está regando (e não está sendo encerrado) não entra de novo.
  if (setor == atual_.setor && !encerrar_ && estado_ != Estado::Trocando) return Resultado::JaNaFila;
  if (setor == proximo_.setor) return Resultado::JaNaFila;
  if (indiceNaFila(setor) >= 0) return Resultado::JaNaFila;
  if (tamanho_ >= CAPACIDADE_FILA) return Resultado::FilaCheia;

  fila_[tamanho_++] = {setor, duracaoS, automatico, 0};
  return Resultado::Aceito;
}

uint8_t Controlador::iniciarCiclo(const uint32_t duracoesS[NUM_SETORES]) {
  uint8_t aceitos = 0;
  for (uint8_t i = 0; i < NUM_SETORES; i++) {
    if (duracoesS[i] > 0 && pedir(i + 1, duracoesS[i]) == Resultado::Aceito) aceitos++;
  }
  return aceitos;
}

void Controlador::pular() {
  // Durante a troca o setor atual já está saindo: não há o que pular.
  if (atual_.setor != 0 && estado_ != Estado::Trocando) encerrar_ = true;
}

bool Controlador::parar(uint8_t setor) {
  if (setor == 0) return false;
  bool achou = false;
  if (setor == atual_.setor) {
    if (estado_ != Estado::Trocando) encerrar_ = true;  // na troca, ele já está saindo
    achou = true;
  }
  if (setor == proximo_.setor) {
    pularProximo_ = true;
    achou = true;
  }
  // Pode estar também na fila: voltou para lá numa troca de ordem.
  int i = indiceNaFila(setor);
  if (i >= 0) {
    removerDaFila(static_cast<size_t>(i));
    achou = true;
  }
  return achou;
}

// Novo tempo que falta. Tirar para no mínimo (sem nunca aumentar o que já era
// menor); acrescentar para no que ainda cabe no tempo máximo do setor.
static uint32_t comAjuste(uint32_t falta, int32_t deltaS, uint32_t cabeS) {
  if (deltaS < 0) {
    uint32_t tira = static_cast<uint32_t>(-static_cast<int64_t>(deltaS));
    uint32_t piso = falta < MINIMO_AJUSTE_S ? falta : MINIMO_AJUSTE_S;
    return falta > piso + tira ? falta - tira : piso;
  }
  uint32_t teto = cabeS > falta ? cabeS : falta;
  uint32_t soma = falta + static_cast<uint32_t>(deltaS);
  return soma > teto ? teto : soma;
}

bool Controlador::situacaoDoTempo(uint8_t setor, uint32_t& falta, uint32_t& regado) const {
  if (setor < 1 || setor > NUM_SETORES) return false;
  if (setor == atual_.setor && atualAtivo()) {
    falta = restanteS();
    regado = atual_.antesS + regadoS();
    return true;
  }
  int i = indiceNaFila(setor);
  if (setor != proximo_.setor && i < 0) return false;
  const Pedido& p = setor == proximo_.setor ? proximo_ : fila_[i];
  falta = p.duracaoS;
  regado = p.antesS;
  return true;
}

uint32_t Controlador::faltaComAjuste(uint8_t setor, int32_t deltaS) const {
  uint32_t falta = 0, regado = 0;
  if (!situacaoDoTempo(setor, falta, regado)) return 0;
  uint32_t maximo = maximoS(setor);
  return comAjuste(falta, deltaS, regado < maximo ? maximo - regado : 0);
}

Mudanca Controlador::ajustarTempo(uint8_t setor, int32_t deltaS) {
  uint32_t falta = 0, regado = 0;
  if (!situacaoDoTempo(setor, falta, regado)) return Mudanca::ForaDaFila;
  uint32_t novo = faltaComAjuste(setor, deltaS);
  if (novo == falta) return Mudanca::NoLimite;
  if (setor == atual_.setor && atualAtivo()) {
    uint32_t nestaS = estado_ == Estado::Regando ? atual_.duracaoS - falta : 0;  // desde que a bomba ligou
    atual_.duracaoS = nestaS + novo;
  } else if (setor == proximo_.setor) {
    proximo_.duracaoS = novo;
  } else {
    fila_[indiceNaFila(setor)].duracaoS = novo;
  }
  revisao_++;
  return Mudanca::Feita;
}

Mudanca Controlador::regarAgora(uint8_t setor) {
  if (setor != 0 && (setor == proximo_.setor || (setor == atual_.setor && atualAtivo()))) return Mudanca::NoLimite;
  int i = indiceNaFila(setor);
  if (i < 0) return Mudanca::ForaDaFila;
  if (estado_ == Estado::Trocando) return Mudanca::EmTroca;

  Pedido escolhido = fila_[i];
  escolhido.automatico = false;  // pedido na hora: não espera o vento
  removerDaFila(static_cast<size_t>(i));
  revisao_++;
  trocaNaHora_ = setor;

  uint32_t falta = atualAtivo() ? restanteS() : 0;
  if (falta == 0) {
    // Nada regando (ou o setor atual já está saindo): é só passar para o começo da fila.
    inserirNaFila(0, escolhido);
    return Mudanca::Feita;
  }

  Pedido volta = atual_;
  volta.duracaoS = falta;
  volta.antesS += regadoS();
  inserirNaFila(0, volta);

  if (estado_ == Estado::Regando) {
    // Bomba ligada: a mesma troca do fim de um setor, abrindo o novo antes de fechar o atual.
    proximo_ = escolhido;
    saidas_.valvula(setor, true);
    mudar(Estado::Trocando, ultimoTickMs_);
  } else {
    // Bomba desligada (abrindo ou pausado): troca as válvulas direto.
    saidas_.valvula(atual_.setor, false);
    saidas_.valvula(setor, true);
    atual_ = escolhido;
    regadoAntesS_ = 0;
    if (estado_ == Estado::AbrindoValvula) mudar(Estado::AbrindoValvula, ultimoTickMs_);  // tempo de a válvula nova abrir
  }
  return Mudanca::Feita;
}

Mudanca Controlador::mover(uint8_t setor, int passos) {
  if (setor != 0 && setor == proximo_.setor) return Mudanca::EmTroca;
  int i = indiceNaFila(setor);
  if (i < 0) return Mudanca::ForaDaFila;
  int ultimo = static_cast<int>(tamanho_) - 1;
  int destino = i + passos;
  if (destino < 0) destino = 0;
  if (destino > ultimo) destino = ultimo;
  if (destino == i) return Mudanca::NoLimite;
  Pedido p = fila_[i];
  removerDaFila(static_cast<size_t>(i));
  inserirNaFila(static_cast<size_t>(destino), p);
  revisao_++;
  return Mudanca::Feita;
}

uint8_t Controlador::consumirTrocaNaHora() {
  uint8_t setor = trocaNaHora_;
  trocaNaHora_ = 0;
  return setor;
}

void Controlador::pararTudo() {
  tamanho_ = 0;
  if (atual_.setor != 0) {
    encerrar_ = true;
    abortar_ = true;
  }
}

bool Controlador::pausar() {
  if (estado_ != Estado::Regando || encerrar_) return false;
  uint32_t falta = restanteS();
  regadoAntesS_ += atual_.duracaoS - falta;
  atual_.duracaoS = falta;
  saidas_.bomba(false);
  mudar(Estado::Pausado, ultimoTickMs_);
  return true;
}

bool Controlador::retomar() {
  if (estado_ != Estado::Pausado) return false;
  // A válvula continua aberta: espera o atraso normal e religa a bomba.
  mudar(Estado::AbrindoValvula, ultimoTickMs_);
  return true;
}

void Controlador::tick(uint32_t agoraMs) {
  ultimoTickMs_ = agoraMs;

  switch (estado_) {
    case Estado::Ocioso: {
      int i = proximoLiberado();
      if (i >= 0) iniciarProximo(agoraMs, static_cast<size_t>(i));
      break;
    }

    case Estado::AbrindoValvula:
      if (encerrar_) {
        // Encerrado antes de a bomba ligar: só fecha a válvula.
        mudar(Estado::FechandoValvula, agoraMs);
      } else if (decorrido(agoraMs) >= config_.atrasoBombaMs) {
        saidas_.bomba(true);
        mudar(Estado::Regando, agoraMs);
      }
      break;

    case Estado::Regando:
      if (encerrar_ || decorrido(agoraMs) >= atual_.duracaoS * 1000UL) {
        int i = abortar_ ? -1 : proximoLiberado();
        if (i >= 0) {
          // Há um próximo setor: abre a válvula dele com a bomba ligada.
          proximo_ = fila_[i];
          removerDaFila(static_cast<size_t>(i));
          saidas_.valvula(proximo_.setor, true);
          mudar(Estado::Trocando, agoraMs);
        } else {
          saidas_.bomba(false);
          mudar(Estado::FechandoValvula, agoraMs);
        }
      }
      break;

    case Estado::Trocando:
      if (abortar_) {
        // Parar tudo no meio da troca: desliga a bomba e fecha as duas válvulas.
        saidas_.bomba(false);
        mudar(Estado::FechandoValvula, agoraMs);
      } else if (decorrido(agoraMs) >= config_.sobreposicaoMs) {
        saidas_.valvula(atual_.setor, false);
        atual_ = proximo_;
        proximo_ = {0, 0, false, 0};
        regadoAntesS_ = 0;
        encerrar_ = pularProximo_;
        pularProximo_ = false;
        mudar(Estado::Regando, agoraMs);
      }
      break;

    case Estado::FechandoValvula:
      if (decorrido(agoraMs) >= config_.atrasoFechamentoMs) {
        saidas_.valvula(atual_.setor, false);
        if (proximo_.setor != 0) saidas_.valvula(proximo_.setor, false);
        atual_ = {0, 0, false, 0};
        proximo_ = {0, 0, false, 0};
        encerrar_ = pularProximo_ = abortar_ = false;
        mudar(Estado::Pausa, agoraMs);
      }
      break;

    case Estado::Pausado:
      // Pular ou parar com a rega pausada: a bomba já está desligada, só fecha a válvula.
      if (encerrar_) {
        mudar(Estado::FechandoValvula, agoraMs);
      } else if (config_.pausaMaximaS != 0 && decorrido(agoraMs) >= config_.pausaMaximaS * 1000UL) {
        // Pausa esquecida: para tudo, para a válvula não ficar aberta nem a fila presa.
        pararTudo();
        pausaVencida_ = true;
      }
      break;

    case Estado::Pausa:
      if (decorrido(agoraMs) >= config_.pausaEntreSetoresMs) {
        mudar(Estado::Ocioso, agoraMs);
        int i = proximoLiberado();
        if (i >= 0) iniciarProximo(agoraMs, static_cast<size_t>(i));
      }
      break;
  }
}

uint32_t Controlador::restanteS() const {
  switch (estado_) {
    case Estado::AbrindoValvula:
    case Estado::Pausado:
      return atual_.duracaoS;
    case Estado::Regando: {
      uint32_t passadoS = decorrido(ultimoTickMs_) / 1000UL;
      return passadoS >= atual_.duracaoS ? 0 : atual_.duracaoS - passadoS;
    }
    default:
      return 0;
  }
}

uint32_t Controlador::regadoS() const {
  if (atual_.setor == 0) return 0;
  return regadoAntesS_ + (estado_ == Estado::Regando ? atual_.duracaoS - restanteS() : 0);
}

uint32_t Controlador::pausaRestanteS() const {
  if (estado_ != Estado::Pausado || config_.pausaMaximaS == 0) return 0;
  uint32_t passou = decorrido(ultimoTickMs_) / 1000UL;
  return passou >= config_.pausaMaximaS ? 0 : config_.pausaMaximaS - passou;
}

bool Controlador::consumirPausaVencida() {
  bool vencida = pausaVencida_;
  pausaVencida_ = false;
  return vencida;
}

Pedido Controlador::itemFila(size_t indice) const {
  if (indice >= tamanho_) return {0, 0, false, 0};
  return fila_[indice];
}

int Controlador::indiceNaFila(uint8_t setor) const {
  for (size_t i = 0; i < tamanho_; i++) {
    if (fila_[i].setor == setor) return static_cast<int>(i);
  }
  return -1;
}

void Controlador::removerDaFila(size_t indice) {
  for (size_t i = indice; i + 1 < tamanho_; i++) fila_[i] = fila_[i + 1];
  tamanho_--;
}

// Só é chamada quando há lugar: a fila cabe um pedido de cada setor.
void Controlador::inserirNaFila(size_t indice, const Pedido& pedido) {
  if (tamanho_ >= CAPACIDADE_FILA) return;
  if (indice > tamanho_) indice = tamanho_;
  for (size_t i = tamanho_; i > indice; i--) fila_[i] = fila_[i - 1];
  fila_[indice] = pedido;
  tamanho_++;
}

bool Controlador::atualAtivo() const {
  return atual_.setor != 0 && !encerrar_ &&
         (estado_ == Estado::AbrindoValvula || estado_ == Estado::Regando || estado_ == Estado::Pausado);
}

uint32_t Controlador::maximoS(uint8_t setor) const {
  return config_.tempoMaximoSetorS[setor - 1] != 0 ? config_.tempoMaximoSetorS[setor - 1] : config_.tempoMaximoS;
}

bool Controlador::segurado(const Pedido& p) const {
  return segurarAspersao_ && p.automatico && p.setor >= 1 && p.setor <= NUM_SETORES && config_.aspersao[p.setor - 1];
}

int Controlador::proximoLiberado() const {
  for (size_t i = 0; i < tamanho_; i++) {
    if (!segurado(fila_[i])) return static_cast<int>(i);
  }
  return -1;
}

bool Controlador::temAspersaoAutomaticaNaFila() const {
  for (size_t i = 0; i < tamanho_; i++) {
    const Pedido& p = fila_[i];
    if (p.automatico && p.setor >= 1 && p.setor <= NUM_SETORES && config_.aspersao[p.setor - 1]) return true;
  }
  return false;
}

bool Controlador::esperandoVento() const {
  return estado_ == Estado::Ocioso && tamanho_ > 0 && proximoLiberado() < 0;
}

void Controlador::iniciarProximo(uint32_t agoraMs, size_t indice) {
  atual_ = fila_[indice];
  removerDaFila(indice);
  encerrar_ = false;
  regadoAntesS_ = 0;
  saidas_.valvula(atual_.setor, true);
  mudar(Estado::AbrindoValvula, agoraMs);
}

void Controlador::mudar(Estado novo, uint32_t agoraMs) {
  estado_ = novo;
  inicioEstadoMs_ = agoraMs;
}

const char* nomeEstado(Estado estado) {
  switch (estado) {
    case Estado::Ocioso: return "ocioso";
    case Estado::AbrindoValvula: return "abrindo valvula";
    case Estado::Regando: return "regando";
    case Estado::Trocando: return "trocando de setor";
    case Estado::FechandoValvula: return "fechando valvula";
    case Estado::Pausa: return "pausa";
    case Estado::Pausado: return "pausado";
  }
  return "?";
}

}  // namespace sabia
