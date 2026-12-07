// Testes da espera pelo vento na aspersão.

#include <math.h>
#include <unity.h>

#include "Vento.h"

using namespace sabia;

static const uint32_t MIN = 60000UL;

void setUp() {}
void tearDown() {}

static ConfigVento configTeste() {
  ConfigVento c;
  c.ativo = true;
  c.limiteMs = 4.0f;
  c.folgaMs = 1.0f;
  c.esperaMaxMin = 120;
  c.esperaExtraMaxMin = 180;
  return c;
}

void test_desligado_nao_segura() {
  DecisaoVento d;
  ConfigVento c = configTeste();
  c.ativo = false;
  PrevisaoVento p;
  TEST_ASSERT_FALSE(d.tick(0, 9.0f, p, true, c));
}

void test_vento_fraco_nao_segura() {
  DecisaoVento d;
  PrevisaoVento p;
  TEST_ASSERT_FALSE(d.tick(0, 2.0f, p, true, configTeste()));
  TEST_ASSERT_EQUAL(FaseVento::Livre, d.fase());
}

void test_sem_leitura_nao_segura() {
  DecisaoVento d;
  PrevisaoVento p;
  TEST_ASSERT_FALSE(d.tick(0, NAN, p, true, configTeste()));
}

void test_folga_evita_liga_desliga() {
  DecisaoVento d;
  PrevisaoVento p;
  ConfigVento c = configTeste();
  TEST_ASSERT_TRUE(d.tick(0, 4.5f, p, true, c));
  TEST_ASSERT_TRUE(d.tick(1 * MIN, 3.5f, p, true, c));   // caiu, mas não abaixo de 3
  TEST_ASSERT_FALSE(d.tick(2 * MIN, 2.9f, p, true, c));  // abaixo de 3: libera
  TEST_ASSERT_EQUAL(FaseVento::Livre, d.fase());
}

void test_previsao_de_piora_rega_depois_do_tempo_maximo() {
  DecisaoVento d;
  ConfigVento c = configTeste();
  PrevisaoVento p;
  p.n = 4;
  p.ms[0] = 6; p.ms[1] = 7; p.ms[2] = 8; p.ms[3] = 7;
  TEST_ASSERT_TRUE(d.tick(0, 6.0f, p, true, c));
  TEST_ASSERT_EQUAL_UINT32(120, d.restanteMin(0));
  TEST_ASSERT_TRUE(d.tick(119 * MIN, 6.0f, p, true, c));
  TEST_ASSERT_FALSE(d.tick(120 * MIN, 6.0f, p, true, c));  // não vai cair: rega já
  TEST_ASSERT_EQUAL(FaseVento::Liberado, d.fase());
  TEST_ASSERT_FALSE(d.tick(121 * MIN, 9.0f, p, true, c));  // liberado continua liberado
}

void test_previsao_de_queda_espera_e_depois_rega() {
  DecisaoVento d;
  ConfigVento c = configTeste();
  PrevisaoVento p;
  p.n = 5;
  p.ms[0] = 6; p.ms[1] = 5; p.ms[2] = 2.5f; p.ms[3] = 2; p.ms[4] = 2;
  d.tick(0, 6.0f, p, true, c);
  TEST_ASSERT_TRUE(d.tick(120 * MIN, 6.0f, p, true, c));  // cai em 2 h: espera mais
  TEST_ASSERT_EQUAL(FaseVento::AguardandoQueda, d.fase());
  TEST_ASSERT_EQUAL_UINT32(120, d.restanteMin(120 * MIN));
  TEST_ASSERT_TRUE(d.tick(239 * MIN, 6.0f, p, true, c));
  TEST_ASSERT_FALSE(d.tick(240 * MIN, 6.0f, p, true, c));  // chegou a hora: rega mesmo assim
  TEST_ASSERT_EQUAL(FaseVento::Liberado, d.fase());
}

void test_espera_extra_tem_limite() {
  DecisaoVento d;
  ConfigVento c = configTeste();
  c.esperaExtraMaxMin = 60;
  PrevisaoVento p;
  p.n = 6;
  for (int h = 0; h < 5; h++) p.ms[h] = 7;
  p.ms[5] = 1;  // só cai em 5 h
  d.tick(0, 7.0f, p, true, c);
  TEST_ASSERT_TRUE(d.tick(120 * MIN, 7.0f, p, true, c));
  TEST_ASSERT_FALSE(d.tick(180 * MIN, 7.0f, p, true, c));  // limite de 60 min a mais
}

void test_sem_aspersao_na_fila_volta_ao_inicio() {
  DecisaoVento d;
  ConfigVento c = configTeste();
  PrevisaoVento p;
  d.tick(0, 6.0f, p, true, c);
  d.tick(200 * MIN, 6.0f, p, true, c);  // liberado (sem previsão)
  TEST_ASSERT_EQUAL(FaseVento::Liberado, d.fase());
  TEST_ASSERT_TRUE(d.tick(201 * MIN, 6.0f, p, false, c));  // fila sem aspersão: zera
  TEST_ASSERT_EQUAL(FaseVento::Livre, d.fase());
  TEST_ASSERT_TRUE(d.tick(202 * MIN, 6.0f, p, true, c));   // nova rega: espera de novo
  TEST_ASSERT_EQUAL(FaseVento::Esperando, d.fase());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_desligado_nao_segura);
  RUN_TEST(test_vento_fraco_nao_segura);
  RUN_TEST(test_sem_leitura_nao_segura);
  RUN_TEST(test_folga_evita_liga_desliga);
  RUN_TEST(test_previsao_de_piora_rega_depois_do_tempo_maximo);
  RUN_TEST(test_previsao_de_queda_espera_e_depois_rega);
  RUN_TEST(test_espera_extra_tem_limite);
  RUN_TEST(test_sem_aspersao_na_fila_volta_ao_inicio);
  return UNITY_END();
}
