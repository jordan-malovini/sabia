// SABIÁ - controlador de setores e bomba
//
// Lógica pura, sem Arduino: recebe o tempo em tick() e comanda as saídas por
// uma interface. Assim ela roda igual no ESP32, no Wokwi e nos testes do PC.
//
// Garantias:
//  - um setor regando por vez (RF03). Na troca entre setores da fila, a válvula
//    do próximo abre antes de a do atual fechar (sobreposição) e a bomba
//    continua ligada: ela não fica ligando e desligando a cada setor, e nunca
//    trabalha contra todas as válvulas fechadas;
//  - a bomba só liga com uma válvula aberta e desliga antes de a última fechar (RF05);
//  - nenhuma rega passa do tempo máximo configurado (RF13).

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sabia {

constexpr uint8_t NUM_SETORES = 8;
constexpr size_t CAPACIDADE_FILA = NUM_SETORES;

// Saídas físicas. No ESP32 vira os relés; nos testes, um registro de eventos.
class Saidas {
 public:
  virtual ~Saidas() = default;
  virtual void valvula(uint8_t setor, bool aberta) = 0;  // setor de 1 a 8
  virtual void bomba(bool ligada) = 0;
};

struct Config {
  uint32_t atrasoBombaMs = 2000;          // válvula abre -> bomba liga
  uint32_t atrasoFechamentoMs = 1000;     // bomba desliga -> válvula fecha
  uint32_t sobreposicaoMs = 2000;         // troca: as duas válvulas abertas, bomba ligada
  uint32_t pausaEntreSetoresMs = 3000;    // depois de a bomba desligar, antes de religar
  uint32_t tempoMaximoS = 60UL * 60UL;    // limite de uma rega (RF13)
  uint32_t pausaMaximaS = 60UL * 60UL;    // pausa esquecida: passado isso, para tudo (0 = sem limite)
  uint32_t tempoMaximoSetorS[NUM_SETORES] = {};  // limite por setor; 0 = usa o geral
  bool setorDesativado[NUM_SETORES] = {};        // setor que não pode regar
  bool aspersao[NUM_SETORES] = {};               // setor por aspersão (espera o vento nas regas automáticas)
};

enum class Estado : uint8_t {
  Ocioso,           // nada ligado
  AbrindoValvula,   // válvula aberta, esperando para ligar a bomba
  Regando,          // válvula e bomba ligadas
  Trocando,         // válvula atual e a próxima abertas, bomba ligada
  FechandoValvula,  // bomba desligada, esperando para fechar a válvula
  Pausa,            // tudo desligado, intervalo antes de religar a bomba
  Pausado,          // rega pausada pelo usuário: bomba desligada, válvula aberta, tempo parado
};

enum class Resultado : uint8_t {
  Aceito,
  SetorInvalido,
  DuracaoInvalida,
  JaNaFila,   // o setor já está regando ou esperando
  FilaCheia,
  SetorDesativado,
};

struct Pedido {
  uint8_t setor;
  uint32_t duracaoS;
  bool automatico;  // veio da agenda: setor de aspersão pode esperar o vento
};

class Controlador {
 public:
  explicit Controlador(Saidas& saidas, const Config& config = Config());

  // Desliga todas as saídas e zera o estado. Chamar no boot.
  void iniciar();

  // Troca os ajustes. Vale para os próximos pedidos e as próximas fases;
  // o que já está na fila mantém a duração com que entrou.
  void definirConfig(const Config& config) { config_ = config; }
  const Config& config() const { return config_; }

  // Pede a rega de um setor. Durações acima do máximo (do setor ou geral) são cortadas no máximo.
  Resultado pedir(uint8_t setor, uint32_t duracaoS, bool automatico = false);

  // Modo ciclo: enfileira, em ordem, os setores com duração maior que zero.
  // Retorna quantos setores entraram na fila.
  uint8_t iniciarCiclo(const uint32_t duracoesS[NUM_SETORES]);

  void pular();                 // encerra o setor atual e segue a fila (sem desligar a bomba)
  bool parar(uint8_t setor);    // encerra ou tira da fila um setor
  void pararTudo();             // esvazia a fila e encerra o setor atual

  // Vento forte: setores de aspersão de rega automática não começam; os outros
  // passam na frente. Se só sobram eles, tudo fica desligado esperando.
  void segurarAspersao(bool segurar) { segurarAspersao_ = segurar; }
  bool temAspersaoAutomaticaNaFila() const;
  bool esperandoVento() const;  // parado só porque a aspersão está esperando o vento
  bool pausar();                // desliga a bomba e congela o tempo do setor atual
  bool retomar();               // religa o setor pausado com o tempo que faltava
  bool pausado() const { return estado_ == Estado::Pausado; }
  bool consumirPausaVencida();  // true uma vez, depois de a pausa passar do limite e parar tudo
  // Quanto o setor atual já regou, sem o tempo pausado. Vale regando, pausado ou religando.
  uint32_t regadoS() const;
  uint32_t pausaRestanteS() const;  // quanto falta para a pausa parar tudo; 0 sem pausa ou sem limite

  // Avança a máquina de estados. Chamar sempre no loop, com millis().
  void tick(uint32_t agoraMs);

  Estado estado() const { return estado_; }
  uint8_t setorAtivo() const { return atual_.setor; }  // 0 se nenhum
  uint32_t duracaoAtualS() const { return atual_.duracaoS; }
  uint8_t proximoSetor() const { return proximo_.setor; }  // só durante a troca
  Pedido proximoPedido() const { return proximo_; }
  uint32_t restanteS() const;
  size_t tamanhoFila() const { return tamanho_; }
  Pedido itemFila(size_t indice) const;

 private:
  bool naFila(uint8_t setor) const;
  void removerDaFila(size_t indice);
  void iniciarProximo(uint32_t agoraMs, size_t indice);
  int proximoLiberado() const;  // índice na fila do primeiro que pode começar; -1 se nenhum
  bool segurado(const Pedido& p) const;
  void mudar(Estado novo, uint32_t agoraMs);
  uint32_t decorrido(uint32_t agoraMs) const { return agoraMs - inicioEstadoMs_; }

  Saidas& saidas_;
  Config config_;

  Estado estado_ = Estado::Ocioso;
  uint32_t inicioEstadoMs_ = 0;
  uint32_t ultimoTickMs_ = 0;
  Pedido atual_ = {0, 0, false};
  Pedido proximo_ = {0, 0, false};   // setor que está entrando, durante a troca
  bool encerrar_ = false;     // encerrar o setor atual
  bool pularProximo_ = false; // encerrar o setor que está entrando, assim que entrar
  bool abortar_ = false;      // parar tudo
  bool segurarAspersao_ = false;
  uint32_t regadoAntesS_ = 0;  // o que o setor atual regou antes das pausas
  bool pausaVencida_ = false;

  Pedido fila_[CAPACIDADE_FILA] = {};
  size_t tamanho_ = 0;
};

const char* nomeEstado(Estado estado);

}  // namespace sabia
