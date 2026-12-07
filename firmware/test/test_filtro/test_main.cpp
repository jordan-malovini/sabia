// Testes do filtro de leituras impossíveis.

#include <math.h>
#include <unity.h>

#include "Filtro.h"

using namespace sabia;

void setUp() {}
void tearDown() {}

void test_variacao_normal_passa() {
  FiltroSalto f(1.0f, 1.0f);
  TEST_ASSERT_TRUE(f.filtrar(25.0f, 0) == 25.0f);
  TEST_ASSERT_TRUE(f.filtrar(25.4f, 10000) == 25.4f);
  TEST_ASSERT_TRUE(f.filtrar(26.0f, 20000) == 26.0f);
}

void test_salto_isolado_e_descartado() {
  FiltroSalto f(1.0f, 1.0f);
  f.filtrar(28.0f, 0);
  TEST_ASSERT_TRUE(isnan(f.filtrar(2.3f, 10000)));   // queda de 25 °C em 10 s
  TEST_ASSERT_TRUE(f.filtrar(28.1f, 20000) == 28.1f);  // volta ao normal
  TEST_ASSERT_EQUAL(1, f.descartadas());
}

void test_salto_repetido_vira_valor_novo() {
  FiltroSalto f(1.0f, 1.0f, 3);
  f.filtrar(28.0f, 0);
  TEST_ASSERT_TRUE(isnan(f.filtrar(18.0f, 10000)));
  TEST_ASSERT_TRUE(isnan(f.filtrar(18.1f, 20000)));
  TEST_ASSERT_TRUE(f.filtrar(18.0f, 30000) == 18.0f);  // terceira seguida: é real
  TEST_ASSERT_TRUE(f.filtrar(18.2f, 40000) == 18.2f);
}

void test_depois_de_muito_tempo_aceita() {
  FiltroSalto f(1.0f, 1.0f);
  f.filtrar(30.0f, 0);
  TEST_ASSERT_TRUE(f.filtrar(20.0f, 40UL * 60UL * 1000UL) == 20.0f);  // 40 min sem leitura
}

void test_nan_nao_muda_nada() {
  FiltroSalto f(1.0f, 1.0f);
  f.filtrar(25.0f, 0);
  TEST_ASSERT_TRUE(isnan(f.filtrar(NAN, 10000)));
  TEST_ASSERT_TRUE(f.filtrar(25.5f, 20000) == 25.5f);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_variacao_normal_passa);
  RUN_TEST(test_salto_isolado_e_descartado);
  RUN_TEST(test_salto_repetido_vira_valor_novo);
  RUN_TEST(test_depois_de_muito_tempo_aceita);
  RUN_TEST(test_nan_nao_muda_nada);
  return UNITY_END();
}
