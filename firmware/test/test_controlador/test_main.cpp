// Testes da fila de setores e da sequência válvula/bomba.
// Rodar no PC: pio test -e native

#include <unity.h>

#include "Controlador.h"
#include "Medidor.h"
#include "Retomada.h"

using namespace sabia;

// Registra as saídas e falha o teste se alguma regra de segurança for quebrada.
class SaidasFalsas : public Saidas {
 public:
  bool valvulas[NUM_SETORES + 1] = {};
  bool bombaLigada = false;
  int aberturas[NUM_SETORES + 1] = {};
  int partidas = 0;  // quantas vezes a bomba ligou

  void valvula(uint8_t setor, bool aberta) override {
    TEST_ASSERT_TRUE_MESSAGE(setor >= 1 && setor <= NUM_SETORES, "setor fora da faixa");
    if (!aberta) {
      // A bomba nunca pode ficar ligada contra todas as válvulas fechadas.
      TEST_ASSERT_FALSE_MESSAGE(bombaLigada && valvulas[setor] && abertas() == 1,
                                "ultima valvula fechou com a bomba ligada");
    } else {
      // Duas válvulas só na troca de setor, com a bomba ligada; nunca três.
      if (abertas() >= 1) TEST_ASSERT_TRUE_MESSAGE(bombaLigada, "segunda valvula abriu com a bomba desligada");
      TEST_ASSERT_TRUE_MESSAGE(abertas() <= 1, "tres valvulas abertas ao mesmo tempo");
      aberturas[setor]++;
    }
    valvulas[setor] = aberta;
  }

  void bomba(bool ligada) override {
    if (ligada) TEST_ASSERT_EQUAL_MESSAGE(1, abertas(), "bomba ligou sem valvula aberta");
    if (ligada && !bombaLigada) partidas++;
    bombaLigada = ligada;
  }

  int abertas() const {
    int n = 0;
    for (uint8_t s = 1; s <= NUM_SETORES; s++) n += valvulas[s] ? 1 : 0;
    return n;
  }
};

static Config configTeste() {
  Config c;
  c.atrasoBombaMs = 2000;
  c.atrasoFechamentoMs = 1000;
  c.pausaEntreSetoresMs = 3000;
  c.sobreposicaoMs = 2000;
  c.tempoMaximoS = 600;
  return c;
}

// Avança o tempo de 100 em 100 ms, como o loop faria.
static uint32_t agora = 0;
static void avancar(Controlador& c, uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 100) c.tick(agora += 100);
}

void setUp() { agora = 0; }
void tearDown() {}

void test_sequencia_valvula_bomba() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  TEST_ASSERT_EQUAL(Resultado::Aceito, c.pedir(3, 10));
  c.tick(agora);
  TEST_ASSERT_TRUE(s.valvulas[3]);
  TEST_ASSERT_FALSE(s.bombaLigada);

  avancar(c, 1900);
  TEST_ASSERT_FALSE(s.bombaLigada);  // ainda dentro dos 2 s
  avancar(c, 100);
  TEST_ASSERT_TRUE(s.bombaLigada);
  TEST_ASSERT_EQUAL(Estado::Regando, c.estado());

  avancar(c, 10000);
  TEST_ASSERT_FALSE(s.bombaLigada);  // bomba desliga primeiro
  TEST_ASSERT_TRUE(s.valvulas[3]);   // válvula ainda aberta

  avancar(c, 1000);
  TEST_ASSERT_FALSE(s.valvulas[3]);
  TEST_ASSERT_EQUAL(Estado::Pausa, c.estado());

  avancar(c, 3000);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
}

void test_fila_um_setor_por_vez() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 5);
  c.pedir(2, 5);
  c.pedir(3, 5);
  c.tick(agora);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  TEST_ASSERT_EQUAL(2, c.tamanhoFila());

  avancar(c, 60000);  // tempo de sobra para os três
  TEST_ASSERT_EQUAL(1, s.aberturas[1]);
  TEST_ASSERT_EQUAL(1, s.aberturas[2]);
  TEST_ASSERT_EQUAL(1, s.aberturas[3]);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
  TEST_ASSERT_EQUAL_MESSAGE(1, s.partidas, "a bomba deve ligar uma vez so para a fila inteira");
}

void test_troca_com_sobreposicao() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 5);
  c.pedir(2, 5);
  c.tick(agora);
  avancar(c, 2000 + 5000);            // abre, liga a bomba e rega 5 s
  TEST_ASSERT_EQUAL(Estado::Trocando, c.estado());
  TEST_ASSERT_TRUE(s.valvulas[1]);
  TEST_ASSERT_TRUE(s.valvulas[2]);    // as duas abertas na troca
  TEST_ASSERT_TRUE(s.bombaLigada);    // e a bomba continua ligada

  avancar(c, 2000);
  TEST_ASSERT_FALSE(s.valvulas[1]);
  TEST_ASSERT_TRUE(s.valvulas[2]);
  TEST_ASSERT_TRUE(s.bombaLigada);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  TEST_ASSERT_EQUAL(5, c.restanteS());

  avancar(c, 5000 + 1000 + 100);      // último setor: bomba desliga, depois a válvula fecha
  TEST_ASSERT_FALSE(s.bombaLigada);
  TEST_ASSERT_EQUAL(0, s.abertas());
  TEST_ASSERT_EQUAL(1, s.partidas);
}

void test_parar_tudo_durante_a_troca() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 5);
  c.pedir(2, 5);
  c.pedir(3, 5);
  c.tick(agora);
  avancar(c, 2000 + 5000 + 500);
  TEST_ASSERT_EQUAL(Estado::Trocando, c.estado());

  c.pararTudo();
  avancar(c, 100);
  TEST_ASSERT_FALSE(s.bombaLigada);
  avancar(c, 1000);
  TEST_ASSERT_EQUAL(0, s.abertas());
  avancar(c, 10000);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
  TEST_ASSERT_EQUAL(0, s.aberturas[3]);
}

void test_parar_o_setor_que_esta_entrando() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 5);
  c.pedir(2, 50);
  c.pedir(3, 5);
  c.tick(agora);
  avancar(c, 2000 + 5000 + 500);
  TEST_ASSERT_EQUAL(2, c.proximoSetor());
  TEST_ASSERT_TRUE(c.parar(2));       // o 2 entra e sai em seguida, direto para o 3
  avancar(c, 2000 + 2000 + 500);
  TEST_ASSERT_EQUAL(3, c.setorAtivo());
  TEST_ASSERT_TRUE(s.bombaLigada);
  TEST_ASSERT_EQUAL(1, s.partidas);
}

void test_setor_repetido_nao_entra() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(4, 5);
  c.tick(agora);
  TEST_ASSERT_EQUAL(Resultado::JaNaFila, c.pedir(4, 5));  // já regando
  c.pedir(5, 5);
  TEST_ASSERT_EQUAL(Resultado::JaNaFila, c.pedir(5, 5));  // já na fila
}

void test_pedidos_invalidos() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  TEST_ASSERT_EQUAL(Resultado::SetorInvalido, c.pedir(0, 5));
  TEST_ASSERT_EQUAL(Resultado::SetorInvalido, c.pedir(9, 5));
  TEST_ASSERT_EQUAL(Resultado::DuracaoInvalida, c.pedir(1, 0));
}

void test_tempo_maximo() {
  SaidasFalsas s;
  Controlador c(s, configTeste());  // máximo de 600 s
  c.iniciar();

  c.pedir(1, 99999);
  TEST_ASSERT_EQUAL(600, c.itemFila(0).duracaoS);
}

void test_tempo_maximo_por_setor() {
  SaidasFalsas saidas;
  Config cfg = configTeste();
  cfg.tempoMaximoSetorS[2] = 120;  // setor 3: no máximo 2 min
  Controlador c(saidas, cfg);
  c.iniciar();
  TEST_ASSERT_EQUAL(Resultado::Aceito, c.pedir(3, 900));
  TEST_ASSERT_EQUAL(Resultado::Aceito, c.pedir(4, 900));
  TEST_ASSERT_EQUAL_UINT32(120, c.itemFila(0).duracaoS);  // limite do setor
  TEST_ASSERT_EQUAL_UINT32(600, c.itemFila(1).duracaoS);  // limite geral
}

void test_setor_desativado_nao_rega() {
  SaidasFalsas saidas;
  Controlador c(saidas, configTeste());
  c.iniciar();
  Config cfg = configTeste();
  cfg.setorDesativado[4] = true;
  c.definirConfig(cfg);
  TEST_ASSERT_EQUAL(Resultado::SetorDesativado, c.pedir(5, 60));
  uint32_t todos[NUM_SETORES];
  for (auto& d : todos) d = 60;
  TEST_ASSERT_EQUAL_UINT8(NUM_SETORES - 1, c.iniciarCiclo(todos));
  avancar(c, 9UL * 80 * 1000);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
  TEST_ASSERT_EQUAL(0, saidas.aberturas[5]);
  TEST_ASSERT_EQUAL(1, saidas.aberturas[4]);
  TEST_ASSERT_EQUAL(1, saidas.aberturas[6]);
}

void test_pular_segue_a_fila() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 100);
  c.pedir(2, 100);
  c.tick(agora);
  avancar(c, 5000);
  TEST_ASSERT_TRUE(s.bombaLigada);

  c.pular();
  avancar(c, 100);
  TEST_ASSERT_TRUE(s.bombaLigada);    // pular não desliga a bomba: troca com sobreposição
  avancar(c, 2000);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  TEST_ASSERT_FALSE(s.valvulas[1]);
  TEST_ASSERT_EQUAL(1, s.partidas);
}

void test_pular_antes_da_bomba() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(6, 100);
  c.tick(agora);
  avancar(c, 500);
  c.pular();
  avancar(c, 5000);
  TEST_ASSERT_FALSE(s.valvulas[6]);
  TEST_ASSERT_FALSE(s.bombaLigada);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
}

void test_parar_tudo() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 100);
  c.pedir(2, 100);
  c.pedir(3, 100);
  c.tick(agora);
  avancar(c, 3000);

  c.pararTudo();
  avancar(c, 10000);
  TEST_ASSERT_EQUAL(0, c.tamanhoFila());
  TEST_ASSERT_EQUAL(0, s.abertas());
  TEST_ASSERT_FALSE(s.bombaLigada);
  TEST_ASSERT_EQUAL(0, s.aberturas[2]);
}

void test_parar_setor_da_fila() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 5);
  c.pedir(2, 5);
  c.pedir(3, 5);
  c.tick(agora);
  TEST_ASSERT_TRUE(c.parar(2));
  avancar(c, 60000);
  TEST_ASSERT_EQUAL(0, s.aberturas[2]);
  TEST_ASSERT_EQUAL(1, s.aberturas[3]);
}

void test_ciclo_pula_setores_zerados() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  uint32_t duracoes[NUM_SETORES] = {5, 0, 5, 0, 5, 0, 0, 5};
  TEST_ASSERT_EQUAL(4, c.iniciarCiclo(duracoes));
  avancar(c, 120000);
  TEST_ASSERT_EQUAL(1, s.aberturas[1]);
  TEST_ASSERT_EQUAL(0, s.aberturas[2]);
  TEST_ASSERT_EQUAL(1, s.aberturas[8]);
}

void test_millis_estourando() {
  // millis() volta a zero depois de ~49 dias; a conta não pode quebrar.
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  agora = 0xFFFFFFFFUL - 1500;
  c.pedir(1, 5);
  c.tick(agora);
  avancar(c, 2000);
  TEST_ASSERT_TRUE(s.bombaLigada);
  avancar(c, 5000);
  TEST_ASSERT_FALSE(s.bombaLigada);
}

void test_restante() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();

  c.pedir(1, 30);
  c.tick(agora);
  TEST_ASSERT_EQUAL(30, c.restanteS());
  avancar(c, 2000 + 10000);
  TEST_ASSERT_EQUAL(20, c.restanteS());
}

void test_pausar_e_retomar() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(2, 60);
  c.pedir(5, 30);
  c.tick(agora);
  avancar(c, 2000);
  avancar(c, 20000);  // 20 s regando: faltam 40
  TEST_ASSERT_TRUE(c.pausar());
  TEST_ASSERT_EQUAL(Estado::Pausado, c.estado());
  TEST_ASSERT_FALSE(s.bombaLigada);
  TEST_ASSERT_TRUE(s.valvulas[2]);
  TEST_ASSERT_EQUAL_UINT32(40, c.restanteS());

  avancar(c, 120000);  // pausado não anda o tempo nem chama o próximo
  TEST_ASSERT_EQUAL(Estado::Pausado, c.estado());
  TEST_ASSERT_EQUAL_UINT32(40, c.restanteS());
  TEST_ASSERT_FALSE(c.pausar());

  TEST_ASSERT_TRUE(c.retomar());
  avancar(c, 2000);
  TEST_ASSERT_TRUE(s.bombaLigada);
  TEST_ASSERT_EQUAL(Estado::Regando, c.estado());
  avancar(c, 39000);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  avancar(c, 3000);
  TEST_ASSERT_EQUAL(5, c.setorAtivo());  // seguiu a fila
}

void test_pular_e_parar_com_rega_pausada() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 60);
  c.pedir(4, 60);
  c.tick(agora);
  avancar(c, 5000);
  c.pausar();
  c.pular();
  avancar(c, 1100);
  TEST_ASSERT_FALSE(s.valvulas[1]);
  avancar(c, 3100);
  TEST_ASSERT_EQUAL(4, c.setorAtivo());

  avancar(c, 5000);
  c.pausar();
  c.pararTudo();
  avancar(c, 5000);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
  TEST_ASSERT_EQUAL(0, s.abertas());
}

void test_aspersao_espera_o_vento() {
  SaidasFalsas s;
  Config cfg = configTeste();
  cfg.aspersao[0] = true;  // setor 1 é aspersão
  Controlador c(s, cfg);
  c.iniciar();
  c.segurarAspersao(true);
  c.pedir(1, 30, true);   // aspersão da agenda: espera
  c.pedir(2, 30, true);   // gotejo: passa na frente
  c.tick(agora);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  TEST_ASSERT_TRUE(c.temAspersaoAutomaticaNaFila());
  avancar(c, 2000 + 30000 + 1000 + 3000);
  TEST_ASSERT_EQUAL(0, c.setorAtivo());     // só sobrou a aspersão: tudo desligado
  TEST_ASSERT_TRUE(c.esperandoVento());
  TEST_ASSERT_FALSE(s.bombaLigada);
  avancar(c, 60000);
  TEST_ASSERT_TRUE(c.esperandoVento());
  c.segurarAspersao(false);                 // vento baixou
  avancar(c, 100);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  TEST_ASSERT_FALSE(c.esperandoVento());
}

void test_aspersao_na_mao_nao_espera_o_vento() {
  SaidasFalsas s;
  Config cfg = configTeste();
  cfg.aspersao[0] = true;
  Controlador c(s, cfg);
  c.iniciar();
  c.segurarAspersao(true);
  c.pedir(1, 30);  // ligado na mão
  c.tick(agora);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
}

void test_pausa_esquecida_para_tudo() {
  SaidasFalsas s;
  Config cfg = configTeste();
  cfg.pausaMaximaS = 600;
  Controlador c(s, cfg);
  c.iniciar();
  c.pedir(2, 60);
  c.pedir(5, 30);
  c.tick(agora);
  avancar(c, 12000);
  c.pausar();
  TEST_ASSERT_EQUAL_UINT32(600, c.pausaRestanteS());
  avancar(c, 599000);
  TEST_ASSERT_EQUAL(Estado::Pausado, c.estado());
  TEST_ASSERT_FALSE(c.consumirPausaVencida());
  avancar(c, 2000);
  TEST_ASSERT_TRUE(c.consumirPausaVencida());
  TEST_ASSERT_FALSE(c.consumirPausaVencida());  // avisa uma vez só
  avancar(c, 5000);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
  TEST_ASSERT_EQUAL(0, c.tamanhoFila());
  TEST_ASSERT_EQUAL(0, s.abertas());
  TEST_ASSERT_FALSE(s.bombaLigada);
}

void test_pausa_sem_limite_fica() {
  SaidasFalsas s;
  Config cfg = configTeste();
  cfg.pausaMaximaS = 0;
  Controlador c(s, cfg);
  c.iniciar();
  c.pedir(1, 60);
  c.tick(agora);
  avancar(c, 5000);
  c.pausar();
  avancar(c, 3UL * 3600UL * 1000UL);
  TEST_ASSERT_EQUAL(Estado::Pausado, c.estado());
  TEST_ASSERT_EQUAL_UINT32(0, c.pausaRestanteS());
  TEST_ASSERT_FALSE(c.consumirPausaVencida());
}

void test_regado_nao_conta_a_pausa() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(2, 60);
  c.tick(agora);
  avancar(c, 2000 + 20000);
  TEST_ASSERT_EQUAL_UINT32(20, c.regadoS());
  c.pausar();
  avancar(c, 300000);
  TEST_ASSERT_EQUAL_UINT32(20, c.regadoS());
  c.retomar();
  TEST_ASSERT_EQUAL_UINT32(20, c.regadoS());  // religando
  avancar(c, 2000 + 10000);
  TEST_ASSERT_EQUAL_UINT32(30, c.regadoS());
  c.pausar();
  TEST_ASSERT_EQUAL_UINT32(30, c.regadoS());
  TEST_ASSERT_EQUAL_UINT32(30, c.restanteS());
}

void test_medidor_nao_conta_a_pausa() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  MedidorRega m;
  c.iniciar();
  c.pedir(2, 60);
  c.pedir(5, 30);
  uint32_t medido[NUM_SETORES + 1] = {};
  for (uint32_t t = 0; t < 900000; t += 100) {
    c.tick(agora = t);
    uint8_t setor = 0;
    uint32_t segundos = 0;
    if (m.tick(c.setorAtivo(), c.pausado(), agora, setor, segundos)) medido[setor] = segundos;
    if (t == 22000) c.pausar();    // 20 s regando
    if (t == 622000) c.retomar();  // 10 min parado
  }
  TEST_ASSERT_TRUE(medido[2] >= 62 && medido[2] <= 68);  // 60 s mais as duas aberturas de válvula
  TEST_ASSERT_TRUE(medido[5] >= 29 && medido[5] <= 35);
}

// ----- Trocar a ordem e o tempo com a rega em andamento -----

void test_regar_agora_sem_desligar_a_bomba() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  MedidorRega m;
  c.iniciar();
  c.pedir(1, 60);
  c.pedir(2, 30);
  c.pedir(3, 30);
  c.tick(agora);
  avancar(c, 2000 + 20000);  // 20 s regando o 1
  uint32_t revisao = c.revisao();
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.regarAgora(3));
  TEST_ASSERT_TRUE(c.revisao() != revisao);
  TEST_ASSERT_EQUAL(3, c.consumirTrocaNaHora());
  TEST_ASSERT_EQUAL(0, c.consumirTrocaNaHora());  // avisa uma vez só
  TEST_ASSERT_EQUAL(Estado::Trocando, c.estado());
  TEST_ASSERT_TRUE(s.valvulas[1] && s.valvulas[3] && s.bombaLigada);
  // Se a energia cair agora, volta com o 3 e depois o que falta do 1.
  PontoSalvo p = capturarPonto(c, 0);
  TEST_ASSERT_EQUAL(3, p.n);
  TEST_ASSERT_EQUAL(3, p.itens[0].setor);
  TEST_ASSERT_EQUAL(1, p.itens[1].setor);
  TEST_ASSERT_EQUAL_UINT32(40, p.itens[1].duracaoS);
  avancar(c, 2000);
  TEST_ASSERT_EQUAL(3, c.setorAtivo());
  TEST_ASSERT_FALSE(s.valvulas[1]);
  TEST_ASSERT_EQUAL(2, c.tamanhoFila());
  TEST_ASSERT_EQUAL(1, c.itemFila(0).setor);
  TEST_ASSERT_EQUAL_UINT32(40, c.itemFila(0).duracaoS);
  TEST_ASSERT_EQUAL_UINT32(20, c.itemFila(0).antesS);
  TEST_ASSERT_EQUAL(2, c.itemFila(1).setor);
  avancar(c, 30000 + 2000);  // acaba o 3, volta o 1
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  avancar(c, 40000 + 2000);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  TEST_ASSERT_EQUAL(1, s.partidas);  // a bomba ligou uma vez só
  TEST_ASSERT_EQUAL(2, s.aberturas[1]);
}

void test_regar_agora_com_a_rega_pausada() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 60);
  c.pedir(2, 30);
  c.tick(agora);
  avancar(c, 2000 + 15000);
  c.pausar();
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.regarAgora(2));
  TEST_ASSERT_EQUAL(Estado::Pausado, c.estado());
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  TEST_ASSERT_TRUE(s.valvulas[2]);
  TEST_ASSERT_FALSE(s.valvulas[1]);
  TEST_ASSERT_FALSE(s.bombaLigada);
  TEST_ASSERT_EQUAL_UINT32(0, c.regadoS());
  TEST_ASSERT_EQUAL_UINT32(30, c.restanteS());
  TEST_ASSERT_EQUAL_UINT32(45, c.itemFila(0).duracaoS);
  c.retomar();
  avancar(c, 2000 + 30000 + 2000);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  TEST_ASSERT_TRUE(s.bombaLigada);
}

void test_regar_agora_antes_de_a_bomba_ligar() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 60);
  c.pedir(2, 30);
  c.tick(agora);
  avancar(c, 1000);
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.regarAgora(2));
  TEST_ASSERT_EQUAL(Estado::AbrindoValvula, c.estado());
  TEST_ASSERT_TRUE(s.valvulas[2]);
  TEST_ASSERT_FALSE(s.valvulas[1]);
  avancar(c, 1900);
  TEST_ASSERT_FALSE(s.bombaLigada);  // a válvula nova ganha o tempo dela para abrir
  avancar(c, 200);
  TEST_ASSERT_TRUE(s.bombaLigada);
  TEST_ASSERT_EQUAL(1, c.itemFila(0).setor);
  TEST_ASSERT_EQUAL_UINT32(60, c.itemFila(0).duracaoS);
}

void test_regar_agora_recusa() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 5);
  c.pedir(2, 30);
  c.pedir(3, 30);
  c.tick(agora);
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.regarAgora(1));    // já é o da vez
  TEST_ASSERT_EQUAL(Mudanca::ForaDaFila, c.regarAgora(7));
  TEST_ASSERT_EQUAL(Mudanca::ForaDaFila, c.regarAgora(0));
  avancar(c, 2000 + 5000 + 500);  // trocando do 1 para o 2
  TEST_ASSERT_EQUAL(Estado::Trocando, c.estado());
  TEST_ASSERT_EQUAL(Mudanca::EmTroca, c.regarAgora(3));
  TEST_ASSERT_EQUAL(Mudanca::EmTroca, c.mover(2, 1));
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.regarAgora(2));
}

void test_regar_agora_nao_espera_o_vento() {
  SaidasFalsas s;
  Config cfg = configTeste();
  cfg.aspersao[0] = true;
  Controlador c(s, cfg);
  c.iniciar();
  c.segurarAspersao(true);
  c.pedir(2, 30, true);
  c.pedir(1, 30, true);
  c.tick(agora);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  avancar(c, 5000);
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.regarAgora(1));
  avancar(c, 2000);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  TEST_ASSERT_EQUAL(1, s.partidas);
}

void test_mover_na_fila() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  for (uint8_t st = 1; st <= 4; st++) c.pedir(st, 30);
  c.tick(agora);
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.mover(4, -1));  // 2 4 3
  TEST_ASSERT_EQUAL(4, c.itemFila(1).setor);
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.mover(2, -1));
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.mover(2, 8));   // para o fim: 4 3 2
  TEST_ASSERT_EQUAL(4, c.itemFila(0).setor);
  TEST_ASSERT_EQUAL(3, c.itemFila(1).setor);
  TEST_ASSERT_EQUAL(2, c.itemFila(2).setor);
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.mover(2, 1));
  TEST_ASSERT_EQUAL(Mudanca::ForaDaFila, c.mover(1, 1));  // o que está regando não se move
  TEST_ASSERT_EQUAL(Mudanca::ForaDaFila, c.mover(8, 1));
}

void test_ajustar_o_tempo_do_setor_regando() {
  SaidasFalsas s;
  Controlador c(s, configTeste());  // máximo 600 s
  c.iniciar();
  c.pedir(1, 120);
  c.pedir(2, 30);
  c.tick(agora);
  avancar(c, 2000 + 30000);  // 30 s regando: faltam 90
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, 60));
  TEST_ASSERT_EQUAL_UINT32(150, c.restanteS());
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, -120));  // para em 1 min
  TEST_ASSERT_EQUAL_UINT32(60, c.restanteS());
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.ajustarTempo(1, -60));
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, 3600));  // corta no máximo do setor
  TEST_ASSERT_EQUAL_UINT32(570, c.restanteS());
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.ajustarTempo(1, 60));
  TEST_ASSERT_EQUAL_UINT32(30, c.regadoS());
  avancar(c, 569000);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  avancar(c, 3000);
  TEST_ASSERT_EQUAL(2, c.setorAtivo());
  TEST_ASSERT_EQUAL(Mudanca::ForaDaFila, c.ajustarTempo(1, 60));
}

void test_ajustar_o_tempo_com_pausa_e_antes_da_bomba() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 300);
  c.tick(agora);
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, 60));  // abrindo a válvula
  TEST_ASSERT_EQUAL_UINT32(360, c.restanteS());
  avancar(c, 2000 + 100000);
  c.pausar();
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, -60));  // pausado
  TEST_ASSERT_EQUAL_UINT32(200, c.restanteS());
  c.retomar();
  avancar(c, 2000 + 50000);
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, 3600));
  TEST_ASSERT_EQUAL_UINT32(450, c.restanteS());  // 600 de máximo menos 150 já regados
  TEST_ASSERT_EQUAL_UINT32(150, c.regadoS());
}

void test_ajuste_perto_do_fim_nao_aumenta_ao_tirar() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 30);
  c.tick(agora);
  avancar(c, 2000 + 10000);  // faltam 20 s
  TEST_ASSERT_EQUAL(Mudanca::NoLimite, c.ajustarTempo(1, -60));
  TEST_ASSERT_EQUAL_UINT32(20, c.restanteS());
}

void test_ajustar_o_tempo_na_fila_depois_de_trocar() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 300);
  c.pedir(2, 60);
  c.tick(agora);
  avancar(c, 2000 + 100000);
  c.regarAgora(2);
  avancar(c, 2000);
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, 3600));
  TEST_ASSERT_EQUAL_UINT32(500, c.itemFila(0).duracaoS);  // já regou 100 dos 600
  TEST_ASSERT_EQUAL(Mudanca::Feita, c.ajustarTempo(1, -60));
  TEST_ASSERT_EQUAL_UINT32(440, c.itemFila(0).duracaoS);
}

void test_parar_na_troca_quem_voltou_para_a_fila() {
  SaidasFalsas s;
  Controlador c(s, configTeste());
  c.iniciar();
  c.pedir(1, 60);
  c.pedir(2, 30);
  c.tick(agora);
  avancar(c, 2000 + 10000);
  c.regarAgora(2);
  TEST_ASSERT_TRUE(c.parar(1));  // saindo na troca e também de volta na fila
  TEST_ASSERT_EQUAL(0, c.tamanhoFila());
  avancar(c, 2000 + 30000 + 5000);
  TEST_ASSERT_EQUAL(Estado::Ocioso, c.estado());
  TEST_ASSERT_EQUAL(1, s.aberturas[1]);
  TEST_ASSERT_EQUAL(0, s.abertas());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_sequencia_valvula_bomba);
  RUN_TEST(test_fila_um_setor_por_vez);
  RUN_TEST(test_troca_com_sobreposicao);
  RUN_TEST(test_parar_tudo_durante_a_troca);
  RUN_TEST(test_parar_o_setor_que_esta_entrando);
  RUN_TEST(test_setor_repetido_nao_entra);
  RUN_TEST(test_pedidos_invalidos);
  RUN_TEST(test_tempo_maximo);
  RUN_TEST(test_tempo_maximo_por_setor);
  RUN_TEST(test_setor_desativado_nao_rega);
  RUN_TEST(test_pular_segue_a_fila);
  RUN_TEST(test_pular_antes_da_bomba);
  RUN_TEST(test_parar_tudo);
  RUN_TEST(test_parar_setor_da_fila);
  RUN_TEST(test_ciclo_pula_setores_zerados);
  RUN_TEST(test_millis_estourando);
  RUN_TEST(test_restante);
  RUN_TEST(test_pausar_e_retomar);
  RUN_TEST(test_aspersao_espera_o_vento);
  RUN_TEST(test_aspersao_na_mao_nao_espera_o_vento);
  RUN_TEST(test_pular_e_parar_com_rega_pausada);
  RUN_TEST(test_pausa_esquecida_para_tudo);
  RUN_TEST(test_pausa_sem_limite_fica);
  RUN_TEST(test_regado_nao_conta_a_pausa);
  RUN_TEST(test_medidor_nao_conta_a_pausa);
  RUN_TEST(test_regar_agora_sem_desligar_a_bomba);
  RUN_TEST(test_regar_agora_com_a_rega_pausada);
  RUN_TEST(test_regar_agora_antes_de_a_bomba_ligar);
  RUN_TEST(test_regar_agora_recusa);
  RUN_TEST(test_regar_agora_nao_espera_o_vento);
  RUN_TEST(test_mover_na_fila);
  RUN_TEST(test_ajustar_o_tempo_do_setor_regando);
  RUN_TEST(test_ajustar_o_tempo_com_pausa_e_antes_da_bomba);
  RUN_TEST(test_ajuste_perto_do_fim_nao_aumenta_ao_tirar);
  RUN_TEST(test_ajustar_o_tempo_na_fila_depois_de_trocar);
  RUN_TEST(test_parar_na_troca_quem_voltou_para_a_fila);
  return UNITY_END();
}
