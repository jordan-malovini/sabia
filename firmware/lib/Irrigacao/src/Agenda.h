// SABIÁ - agenda de regas
//
// Programas A, B e C, no modelo dos controladores comerciais (Rain Bird, Hunter):
// cada programa tem até 4 horários de início, os dias em que rega, o tempo de
// cada setor e um ajuste percentual. Quando um horário chega, o programa põe
// os setores dele na fila do Controlador, que rega um por vez sem desligar a bomba.
//
// Lógica pura, sem Arduino: recebe a data e a hora em tick().
//
// Garantias:
//  - cada início dispara uma vez por dia, todos os dias permitidos. A marca do
//    último minuto verificado inclui a data (o controlador antigo guardava só
//    a hora e deixava de regar no dia seguinte);
//  - não depende de ler o relógio no segundo exato: minutos perdidos (até 10)
//    são verificados no tick seguinte;
//  - se um programa começa com outro em andamento, ele espera a vez
//    (empilhamento), em vez de ser perdido ou de abrir dois setores juntos;
//  - mudar o relógio, para frente ou para trás, não dispara regas atrasadas;
//  - um início que passou com a placa desligada (queda de energia) pode ser
//    feito depois: ver anotarPerdidos().

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "Controlador.h"

namespace sabia {

constexpr uint8_t NUM_PROGRAMAS = 3;
constexpr uint8_t INICIOS_POR_PROGRAMA = 4;
constexpr uint16_t SEM_HORARIO = 0xFFFF;
constexpr uint8_t MAX_PENDENTES = 8;
constexpr uint8_t AJUSTE_MIN = 5, AJUSTE_MAX = 200;
constexpr uint16_t MINUTOS_MAX_SETOR = 180;
constexpr uint8_t SUSPENSAO_MAX_DIAS = 14;

struct Momento {
  uint16_t ano = 2000;
  uint8_t mes = 1, dia = 1, hora = 0, minuto = 0;
};

uint32_t diasDesde2000(uint16_t ano, uint8_t mes, uint8_t dia);
uint8_t diaDaSemana(uint32_t dias);  // 0 = domingo ... 6 = sábado
uint8_t diaDoMes(uint32_t dias);
uint32_t minutoAbsoluto(const Momento& m);  // minutos desde 01/01/2000

enum class ModoDias : uint8_t {
  Semana,     // dias da semana marcados em diasSemana
  Impares,    // dias ímpares do mês
  Pares,      // dias pares do mês
  Intervalo,  // a cada intervaloDias, contando de diaReferencia
};

struct Programa {
  bool ativo = false;
  uint16_t inicios[INICIOS_POR_PROGRAMA] = {SEM_HORARIO, SEM_HORARIO, SEM_HORARIO, SEM_HORARIO};  // minuto do dia
  ModoDias modo = ModoDias::Semana;
  uint8_t diasSemana = 0x7F;      // bit 0 = domingo ... bit 6 = sábado
  uint8_t intervaloDias = 2;      // 1 a 30
  uint32_t diaReferencia = 0;     // dia em que o intervalo começa a contar
  uint16_t minutosSetor[NUM_SETORES] = {};  // 0 = setor fora do programa
  uint8_t ajustePct = 100;        // ajuste sazonal: 5 a 200 %
};

bool diaPermitido(const Programa& p, uint32_t dias);

// Janela de horário de um setor, com as duas pontas valendo. Se o início é
// depois do fim, a janela atravessa a meia-noite (22:00 a 06:00).
bool dentroDaJanela(uint16_t minutoDoDia, uint16_t inicio, uint16_t fim);

// Quem decide, pelo clima, se um início automático acontece e por quanto
// tempo cada setor rega (o balanço hídrico). Sem decisor, vale o programa.
// Não vale para programas iniciados na mão.
class Decisor {
 public:
  virtual ~Decisor() = default;
  virtual bool adiarInicio() = 0;  // true: este início é pulado (choveu)
  // Tempo de rega do setor (1 a 8). `depoisS` é quanto depois do início do
  // programa o setor deve começar, somando os setores antes dele.
  virtual uint32_t duracao(uint8_t setor, uint32_t programadaS, uint32_t depoisS) = 0;
};

// Inícios de programa que passaram com a placa desligada (queda de energia).
struct Perdidos {
  uint8_t fazer = 0;       // máscara dos programas que ainda vão ser feitos
  uint8_t tarde = 0;       // máscara dos que passaram do limite e não serão feitos
  uint16_t horaFazer = 0;  // minuto do dia do início mais antigo que será feito
  uint16_t horaTarde = 0;  // idem, dos que passaram do limite
};

class Agenda {
 public:
  explicit Agenda(Controlador& controlador) : controlador_(controlador) {}

  void definirDecisor(Decisor* decisor) { decisor_ = decisor; }

  Programa& programa(uint8_t i) { return programas_[i < NUM_PROGRAMAS ? i : 0]; }
  const Programa& programa(uint8_t i) const { return programas_[i < NUM_PROGRAMAS ? i : 0]; }
  Programa* programas() { return programas_; }

  // Chamar no loop, com a data e a hora do relógio. Devolve true quando uma
  // rega perdida na queda começa. Com `segurarPerdidos`, ela continua esperando.
  bool tick(const Momento& agora, bool segurarPerdidos = false);

  // Rega perdida numa queda de energia. Chamar uma vez ao ligar, já com a hora
  // certa e antes do primeiro tick(). `vistoMin` é o último minuto em que a
  // placa estava ligada (0 = não se sabe). `devendo` e `devendoDesdeMin` são o
  // que já esperava quando a placa desligou de novo. O que couber em
  // `limiteMin` (0 = tudo) começa `esperaMin` depois, quando nada estiver regando.
  Perdidos anotarPerdidos(uint32_t vistoMin, const Momento& agora, uint32_t limiteMin, uint32_t esperaMin,
                          uint8_t devendo = 0, uint32_t devendoDesdeMin = 0);
  uint8_t devendo() const { return devendo_; }                    // máscara dos programas esperando
  uint32_t devendoDesdeMin() const { return devendoDesdeMin_; }   // o início perdido mais antigo
  uint32_t faltaParaRecuperarMin(const Momento& agora) const;
  void recuperarAgora() { recuperarEmMin_ = 0; }
  void cancelarPerdidos() { devendo_ = 0; }

  // Inicia um programa agora (ou põe na espera, se algo estiver regando).
  bool iniciarPrograma(uint8_t i);

  // Suspensão por chuva: nenhum programa começa por `dias` dias, contando hoje.
  // 0 cancela a suspensão. Também descarta os programas em espera.
  // Pausa por chuva de `dias` dias de rega. Se hoje ainda tem início marcado,
  // hoje é o primeiro dia; se já passaram todos, a pausa começa amanhã.
  void suspender(uint8_t dias, const Momento& agora);
  uint8_t diasSuspensos(const Momento& agora) const;    // dias de rega que ainda vão ser pulados
  uint8_t diasAteVoltar(const Momento& agora) const;    // dias até a meia-noite em que a pausa acaba (0 = sem pausa)
  uint32_t suspensoAteDia() const { return suspensoAteDia_; }
  void definirSuspensoAteDia(uint32_t dia) { suspensoAteDia_ = dia; }

  // Próximo início agendado. Retorna false se não há nenhum em 31 dias.
  bool proximoInicio(const Momento& agora, uint8_t& programa, uint16_t& minutoDoDia, uint32_t& faltamMin) const;

  uint8_t pendentes() const { return nPendentes_; }
  void cancelarPendentes() { nPendentes_ = 0; devendo_ = 0; }
  uint32_t puladosPorChuva() const { return puladosPorChuva_; }
  uint32_t adiadosPeloClima() const { return adiadosPeloClima_; }  // inícios que o decisor pulou

  // Tempo total de um programa, já com o ajuste, em segundos.
  uint32_t duracaoTotalS(uint8_t i) const;

 private:
  bool temInicioMaisTarde(const Momento& agora) const;  // algum início ainda hoje, depois de agora
  void verificarMinuto(uint32_t minutoAbs);
  void empilhar(uint8_t i, bool manual);
  void liberarPendente();
  uint32_t duracaoSetorS(const Programa& p, uint8_t setor) const;

  Controlador& controlador_;
  Decisor* decisor_ = nullptr;
  uint32_t adiadosPeloClima_ = 0;
  Programa programas_[NUM_PROGRAMAS];
  bool iniciada_ = false;
  uint32_t ultimoMinuto_ = 0;
  uint32_t suspensoAteDia_ = 0;
  uint32_t puladosPorChuva_ = 0;
  uint8_t pendentes_[MAX_PENDENTES] = {};  // índice do programa; o bit 7 marca início na mão
  uint8_t nPendentes_ = 0;
  uint8_t devendo_ = 0;
  uint32_t devendoDesdeMin_ = 0;
  uint32_t recuperarEmMin_ = 0;
};

}  // namespace sabia
