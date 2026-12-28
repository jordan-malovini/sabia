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

// Resultado de mexer numa rega em andamento (ordem da fila ou tempo).
enum class Mudanca : uint8_t {
  Feita,
  ForaDaFila,  // o setor não está regando nem esperando
  EmTroca,     // as válvulas estão no meio de uma troca: tentar em seguida
  NoLimite,    // já é o que se pediu: no mínimo, no máximo, na ponta da fila ou regando
};

// Menos tempo, pela página ou pela tela, para em 1 minuto: para encerrar há o "pular".
constexpr uint32_t MINIMO_AJUSTE_S = 60;

struct Pedido {
  uint8_t setor;
  uint32_t duracaoS;
  bool automatico;  // veio da agenda: setor de aspersão pode esperar o vento
  uint32_t antesS;  // já regado antes de voltar para a fila (conta no tempo máximo)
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

  // Mexer na rega em andamento sem desligar a bomba.
  // regarAgora: um setor da fila passa na frente; o que estava regando volta para
  // o começo da fila com o tempo que faltava.
  Mudanca regarAgora(uint8_t setor);
  Mudanca mover(uint8_t setor, int passos);           // sobe (negativo) ou desce na fila
  Mudanca ajustarTempo(uint8_t setor, int32_t deltaS);  // mais ou menos tempo, até o máximo do setor
  // O que vai faltar depois de um ajuste, sem aplicar (a tela mostra antes).
  // 0 se o setor não está regando nem na fila.
  uint32_t faltaComAjuste(uint8_t setor, int32_t deltaS) const;
  uint32_t revisao() const { return revisao_; }       // muda a cada ordem ou tempo alterado
  uint8_t consumirTrocaNaHora();                      // setor que passou na frente, uma vez; 0 se nenhum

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
  int indiceNaFila(uint8_t setor) const;  // -1 se não está
  void removerDaFila(size_t indice);
  void inserirNaFila(size_t indice, const Pedido& pedido);
  bool atualAtivo() const;  // o setor atual ainda tem o que regar (abrindo, regando ou pausado)
  uint32_t maximoS(uint8_t setor) const;
  // Quanto falta e quanto já regou do setor que rega, do que está entrando ou de um da fila.
  bool situacaoDoTempo(uint8_t setor, uint32_t& falta, uint32_t& regado) const;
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
  Pedido atual_ = {0, 0, false, 0};
  Pedido proximo_ = {0, 0, false, 0};  // setor que está entrando, durante a troca
  bool encerrar_ = false;     // encerrar o setor atual
  bool pularProximo_ = false; // encerrar o setor que está entrando, assim que entrar
  bool abortar_ = false;      // parar tudo
  bool segurarAspersao_ = false;
  uint32_t regadoAntesS_ = 0;  // o que o setor atual regou antes das pausas
  bool pausaVencida_ = false;
  uint32_t revisao_ = 0;
  uint8_t trocaNaHora_ = 0;

  Pedido fila_[CAPACIDADE_FILA] = {};
  size_t tamanho_ = 0;
};

const char* nomeEstado(Estado estado);

}  // namespace sabia
