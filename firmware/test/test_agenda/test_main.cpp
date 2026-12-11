// Testes da agenda de regas (programas A, B e C).
// Rodar no PC: pio test -e native

#include <unity.h>

#include "Agenda.h"

using namespace sabia;

class SaidasSimples : public Saidas {
 public:
  int aberturas[NUM_SETORES + 1] = {};
  void valvula(uint8_t setor, bool aberta) override { if (aberta) aberturas[setor]++; }
  void bomba(bool) override {}
};

static Config configRapida() {
  Config c;
  c.atrasoBombaMs = 100;
  c.atrasoFechamentoMs = 100;
  c.pausaEntreSetoresMs = 100;
  c.sobreposicaoMs = 100;
  c.tempoMaximoS = 3UL * 3600UL;
  return c;
}

static Momento em(uint16_t ano, uint8_t mes, uint8_t dia, uint8_t hora, uint8_t minuto) {
  Momento m;
  m.ano = ano; m.mes = mes; m.dia = dia; m.hora = hora; m.minuto = minuto;
  return m;
}

static uint32_t relogioMs = 0;
// Deixa o controlador terminar tudo o que está na fila.
static void terminarRegas(Controlador& c) {
  c.pararTudo();
  for (int i = 0; i < 100; i++) c.tick(relogioMs += 100);
}
static bool regando(Controlador& c) { return c.setorAtivo() != 0 || c.tamanhoFila() != 0; }

// Programa A: todos os dias às 06:00, 1 min nos setores 1 e 2.
static void programaPadrao(Agenda& a) {
  Programa& p = a.programa(0);
  p.ativo = true;
  p.inicios[0] = 6 * 60;
  p.minutosSetor[0] = 1;
  p.minutosSetor[1] = 1;
}

void setUp() { relogioMs = 0; }
void tearDown() {}

void test_calendario() {
  TEST_ASSERT_EQUAL(0, diasDesde2000(2000, 1, 1));
  TEST_ASSERT_EQUAL(6, diaDaSemana(diasDesde2000(2000, 1, 1)));    // sábado
  TEST_ASSERT_EQUAL(4, diaDaSemana(diasDesde2000(2026, 11, 12)));  // quinta
  TEST_ASSERT_EQUAL(0, diaDaSemana(diasDesde2000(2026, 11, 15)));  // domingo
  TEST_ASSERT_EQUAL(29, diaDoMes(diasDesde2000(2028, 2, 29)));     // ano bissexto
  TEST_ASSERT_EQUAL(1, diaDoMes(diasDesde2000(2028, 3, 1)));
  TEST_ASSERT_EQUAL(31, diaDoMes(diasDesde2000(2026, 12, 31)));
  TEST_ASSERT_EQUAL(1, diasDesde2000(2027, 1, 1) - diasDesde2000(2026, 12, 31));
}

void test_dispara_no_horario() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.tick(em(2026, 11, 12, 5, 59));
  TEST_ASSERT_FALSE(regando(c));
  a.tick(em(2026, 11, 12, 6, 0));
  c.tick(relogioMs += 100);
  TEST_ASSERT_EQUAL(1, c.setorAtivo());
  TEST_ASSERT_EQUAL(1, c.tamanhoFila());  // setor 2 esperando
  a.tick(em(2026, 11, 12, 6, 0));         // o mesmo minuto não dispara de novo
  TEST_ASSERT_EQUAL(0, a.pendentes());
}

// O defeito do controlador antigo: regava um dia e não regava no seguinte,
// porque a marca do último início não incluía a data.
void test_rega_todos_os_dias_no_mesmo_horario() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.tick(em(2026, 11, 12, 5, 59));
  for (uint8_t dia = 12; dia <= 20; dia++) {
    a.tick(em(2026, 11, dia, 5, 59));
    a.tick(em(2026, 11, dia, 6, 0));
    c.tick(relogioMs += 100);
    TEST_ASSERT_TRUE_MESSAGE(regando(c), "deveria regar todos os dias as 06:00");
    terminarRegas(c);
    a.tick(em(2026, 11, dia, 6, 5));
    TEST_ASSERT_FALSE(regando(c));
  }
  TEST_ASSERT_EQUAL(9, s.aberturas[1]);
}

void test_nao_precisa_do_minuto_exato() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.tick(em(2026, 11, 12, 5, 58));
  a.tick(em(2026, 11, 12, 6, 3));  // o loop ficou ocupado e perdeu o minuto das 06:00
  c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
}

void test_dias_da_semana() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.programa(0).diasSemana = (1 << 1) | (1 << 4);  // segunda e quinta
  a.tick(em(2026, 11, 12, 5, 59));
  a.tick(em(2026, 11, 12, 6, 0));  // quinta
  c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
  terminarRegas(c);
  a.tick(em(2026, 11, 13, 5, 59));
  a.tick(em(2026, 11, 13, 6, 0));  // sexta
  c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));
  a.tick(em(2026, 11, 16, 5, 59));
  a.tick(em(2026, 11, 16, 6, 0));  // segunda
  c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
}

void test_dias_impares_pares_e_intervalo() {
  Programa p;
  p.modo = ModoDias::Impares;
  TEST_ASSERT_TRUE(diaPermitido(p, diasDesde2000(2026, 11, 13)));
  TEST_ASSERT_FALSE(diaPermitido(p, diasDesde2000(2026, 11, 12)));
  p.modo = ModoDias::Pares;
  TEST_ASSERT_TRUE(diaPermitido(p, diasDesde2000(2026, 11, 12)));
  p.modo = ModoDias::Intervalo;
  p.intervaloDias = 3;
  p.diaReferencia = diasDesde2000(2026, 11, 12);
  TEST_ASSERT_TRUE(diaPermitido(p, diasDesde2000(2026, 11, 12)));
  TEST_ASSERT_FALSE(diaPermitido(p, diasDesde2000(2026, 11, 13)));
  TEST_ASSERT_FALSE(diaPermitido(p, diasDesde2000(2026, 11, 14)));
  TEST_ASSERT_TRUE(diaPermitido(p, diasDesde2000(2026, 11, 15)));
  TEST_ASSERT_TRUE(diaPermitido(p, diasDesde2000(2026, 12, 3)));  // 21 dias depois
}

void test_varios_horarios_no_mesmo_programa() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.programa(0).inicios[1] = 18 * 60;
  a.tick(em(2026, 11, 12, 5, 59));
  a.tick(em(2026, 11, 12, 6, 0));
  c.tick(relogioMs += 100);
  terminarRegas(c);
  a.tick(em(2026, 11, 12, 17, 59));
  a.tick(em(2026, 11, 12, 18, 0));
  c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
  TEST_ASSERT_EQUAL(2, s.aberturas[1]);
}

void test_empilha_programa_que_comeca_com_outro_regando() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  Programa& b = a.programa(1);
  b.ativo = true;
  b.inicios[0] = 6 * 60 + 1;  // um minuto depois do A
  b.minutosSetor[0] = 2;      // usa o mesmo setor 1
  b.minutosSetor[4] = 2;
  a.tick(em(2026, 11, 12, 5, 59));
  a.tick(em(2026, 11, 12, 6, 0));
  c.tick(relogioMs += 100);
  a.tick(em(2026, 11, 12, 6, 1));
  TEST_ASSERT_EQUAL_MESSAGE(1, a.pendentes(), "o programa B deve esperar o A terminar");
  TEST_ASSERT_EQUAL(1, c.tamanhoFila());  // só o setor 2 do A
  terminarRegas(c);
  a.tick(em(2026, 11, 12, 6, 2));
  c.tick(relogioMs += 100);
  TEST_ASSERT_EQUAL(0, a.pendentes());
  TEST_ASSERT_EQUAL(1, c.setorAtivo());   // agora o setor 1 do B
  TEST_ASSERT_EQUAL(5, c.itemFila(0).setor);
}

void test_suspensao_por_chuva() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.tick(em(2026, 11, 12, 5, 0));
  a.suspender(2, em(2026, 11, 12, 5, 0));  // hoje e amanhã
  TEST_ASSERT_EQUAL(2, a.diasSuspensos(em(2026, 11, 12, 5, 0)));
  a.tick(em(2026, 11, 12, 5, 59)); a.tick(em(2026, 11, 12, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));
  a.tick(em(2026, 11, 13, 5, 59)); a.tick(em(2026, 11, 13, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));
  TEST_ASSERT_EQUAL(2, a.puladosPorChuva());
  TEST_ASSERT_EQUAL(0, a.diasSuspensos(em(2026, 11, 14, 0, 0)));
  a.tick(em(2026, 11, 14, 5, 59)); a.tick(em(2026, 11, 14, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));  // volta sozinho no terceiro dia
}

void test_cancelar_suspensao() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.suspender(5, em(2026, 11, 12, 5, 0));
  a.suspender(0, em(2026, 11, 12, 5, 30));
  a.tick(em(2026, 11, 12, 5, 59)); a.tick(em(2026, 11, 12, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
}

void test_ajuste_percentual() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c);
  Programa& p = a.programa(0);
  p.ativo = true;
  p.minutosSetor[0] = 20;
  p.minutosSetor[1] = 10;
  p.ajustePct = 50;
  TEST_ASSERT_EQUAL(15 * 60, a.duracaoTotalS(0));
  TEST_ASSERT_TRUE(a.iniciarPrograma(0));
  c.tick(relogioMs += 100);
  TEST_ASSERT_EQUAL(10 * 60, c.restanteS());         // setor 1: 20 min x 50 %
  TEST_ASSERT_EQUAL(5 * 60, c.itemFila(0).duracaoS);  // setor 2: 10 min x 50 %
  p.ajustePct = 150;
  TEST_ASSERT_EQUAL(45 * 60, a.duracaoTotalS(0));
}

void test_programa_vazio_ou_inativo_nao_roda() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c);
  TEST_ASSERT_FALSE(a.iniciarPrograma(0));  // sem setores
  programaPadrao(a);
  a.programa(0).ativo = false;
  a.tick(em(2026, 11, 12, 5, 59)); a.tick(em(2026, 11, 12, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));
  TEST_ASSERT_TRUE(a.iniciarPrograma(0));   // manualmente pode, mesmo inativo
}

void test_ajuste_do_relogio_nao_dispara_atrasados() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  a.tick(em(2026, 11, 12, 5, 0));
  a.tick(em(2026, 11, 12, 9, 0));   // relógio adiantado 4 h: o das 06:00 não dispara
  c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));
  a.tick(em(2026, 11, 10, 5, 59));  // relógio atrasado 2 dias: nada quebra
  a.tick(em(2026, 11, 10, 6, 0));
  c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
}

void test_proximo_inicio() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c);
  uint8_t prog = 9; uint16_t minuto = 0; uint32_t faltam = 0;
  TEST_ASSERT_FALSE(a.proximoInicio(em(2026, 11, 12, 10, 0), prog, minuto, faltam));
  programaPadrao(a);
  Programa& b = a.programa(1);
  b.ativo = true; b.inicios[0] = 18 * 60; b.minutosSetor[2] = 5;
  TEST_ASSERT_TRUE(a.proximoInicio(em(2026, 11, 12, 10, 0), prog, minuto, faltam));
  TEST_ASSERT_EQUAL(1, prog);            // B, hoje às 18:00
  TEST_ASSERT_EQUAL(18 * 60, minuto);
  TEST_ASSERT_EQUAL(8 * 60, faltam);
  TEST_ASSERT_TRUE(a.proximoInicio(em(2026, 11, 12, 19, 0), prog, minuto, faltam));
  TEST_ASSERT_EQUAL(0, prog);            // A, amanhã às 06:00
  TEST_ASSERT_EQUAL(11 * 60, faltam);
  a.suspender(3, em(2026, 11, 12, 19, 0));  // depois da última rega: dias 13, 14 e 15
  TEST_ASSERT_EQUAL(3, a.diasSuspensos(em(2026, 11, 12, 19, 0)));
  TEST_ASSERT_TRUE(a.proximoInicio(em(2026, 11, 12, 19, 0), prog, minuto, faltam));
  TEST_ASSERT_EQUAL(0, prog);
  TEST_ASSERT_EQUAL((5 + 72 + 6) * 60, faltam);  // dia 16 às 06:00
}

// Decisor de mentira: adia quando mandado e corta o setor 1 pela metade e pula o 2.
class DecisorFalso : public Decisor {
 public:
  bool adiar = false;
  int consultas = 0;
  bool adiarInicio() override { return adiar; }
  uint32_t ultimoDepoisS = 99999;
  uint32_t duracao(uint8_t setor, uint32_t programadaS, uint32_t depoisS) override {
    consultas++;
    if (setor == 2) ultimoDepoisS = depoisS;
    return setor == 1 ? programadaS / 2 : 0;
  }
};

void test_decisor_ajusta_o_tempo_de_cada_setor() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  DecisorFalso d;
  a.definirDecisor(&d);
  a.tick(em(2026, 11, 12, 5, 59));
  a.tick(em(2026, 11, 12, 6, 0));
  TEST_ASSERT_EQUAL(2, d.consultas);
  TEST_ASSERT_EQUAL(1, c.tamanhoFila());            // o setor 2 foi pulado
  TEST_ASSERT_EQUAL(1, c.itemFila(0).setor);
  TEST_ASSERT_EQUAL(30, c.itemFila(0).duracaoS);    // metade de 1 min
  TEST_ASSERT_EQUAL(30, d.ultimoDepoisS);           // o setor 2 começaria depois dos 30 s do setor 1
}

void test_janela_de_horario() {
  TEST_ASSERT_TRUE(dentroDaJanela(0, 0, 1439));        // o dia todo
  TEST_ASSERT_TRUE(dentroDaJanela(1439, 0, 1439));
  TEST_ASSERT_TRUE(dentroDaJanela(240, 240, 480));     // 04:00 a 08:00, pontas valem
  TEST_ASSERT_TRUE(dentroDaJanela(480, 240, 480));
  TEST_ASSERT_FALSE(dentroDaJanela(481, 240, 480));
  TEST_ASSERT_FALSE(dentroDaJanela(239, 240, 480));
  TEST_ASSERT_TRUE(dentroDaJanela(1380, 1320, 360));   // 22:00 a 06:00, atravessa a meia-noite
  TEST_ASSERT_TRUE(dentroDaJanela(100, 1320, 360));
  TEST_ASSERT_FALSE(dentroDaJanela(720, 1320, 360));
}

void test_decisor_adia_o_inicio_quando_choveu() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  DecisorFalso d;
  d.adiar = true;
  a.definirDecisor(&d);
  a.tick(em(2026, 11, 12, 5, 59));
  a.tick(em(2026, 11, 12, 6, 0));
  c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));
  TEST_ASSERT_EQUAL(1, a.adiadosPeloClima());
  TEST_ASSERT_EQUAL(0, a.puladosPorChuva());  // a pausa manual é contada à parte
  d.adiar = false;                            // no dia seguinte já rega
  a.tick(em(2026, 11, 13, 5, 59));
  a.tick(em(2026, 11, 13, 6, 0));
  c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));
}

// Iniciar na mão é uma ordem: o clima não encurta nem adia.
void test_decisor_nao_vale_para_inicio_manual() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);
  DecisorFalso d;
  d.adiar = true;
  a.definirDecisor(&d);
  TEST_ASSERT_TRUE(a.iniciarPrograma(0));
  TEST_ASSERT_EQUAL(0, d.consultas);
  TEST_ASSERT_EQUAL(2, c.tamanhoFila());
  TEST_ASSERT_EQUAL(60, c.itemFila(0).duracaoS);
  TEST_ASSERT_EQUAL(60, c.itemFila(1).duracaoS);
}

void test_pausa_a_noite_comeca_amanha() {
  SaidasSimples s; Controlador c(s, configRapida()); c.iniciar();
  Agenda a(c); programaPadrao(a);  // rega às 06:00
  a.suspender(1, em(2026, 12, 10, 21, 0));  // à noite, depois da rega do dia
  TEST_ASSERT_EQUAL(1, a.diasSuspensos(em(2026, 12, 10, 21, 0)));
  TEST_ASSERT_EQUAL(2, a.diasAteVoltar(em(2026, 12, 10, 21, 0)));
  a.tick(em(2026, 12, 11, 5, 59)); a.tick(em(2026, 12, 11, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_FALSE(regando(c));  // dia 11 pulado
  a.tick(em(2026, 12, 12, 5, 59)); a.tick(em(2026, 12, 12, 6, 0)); c.tick(relogioMs += 100);
  TEST_ASSERT_TRUE(regando(c));   // volta no dia 12
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_pausa_a_noite_comeca_amanha);
  RUN_TEST(test_calendario);
  RUN_TEST(test_dispara_no_horario);
  RUN_TEST(test_rega_todos_os_dias_no_mesmo_horario);
  RUN_TEST(test_nao_precisa_do_minuto_exato);
  RUN_TEST(test_dias_da_semana);
  RUN_TEST(test_dias_impares_pares_e_intervalo);
  RUN_TEST(test_varios_horarios_no_mesmo_programa);
  RUN_TEST(test_empilha_programa_que_comeca_com_outro_regando);
  RUN_TEST(test_suspensao_por_chuva);
  RUN_TEST(test_cancelar_suspensao);
  RUN_TEST(test_ajuste_percentual);
  RUN_TEST(test_programa_vazio_ou_inativo_nao_roda);
  RUN_TEST(test_ajuste_do_relogio_nao_dispara_atrasados);
  RUN_TEST(test_proximo_inicio);
  RUN_TEST(test_decisor_ajusta_o_tempo_de_cada_setor);
  RUN_TEST(test_decisor_adia_o_inicio_quando_choveu);
  RUN_TEST(test_janela_de_horario);
  RUN_TEST(test_decisor_nao_vale_para_inicio_manual);
  return UNITY_END();
}
