// Testes da fila de alertas por e-mail.
// Rodar no PC: pio test -e native

#include <stdio.h>
#include <string.h>

#include <unity.h>

#include "Alertas.h"

using namespace sabia;

void setUp() {}
void tearDown() {}

void test_guarda_na_ordem_e_ignora_repetido() {
  FilaAlertas f;
  TEST_ASSERT_NULL(f.item(0));
  f.por("um");
  f.por("dois");
  f.por("um");
  f.por("");
  f.por(nullptr);
  TEST_ASSERT_EQUAL(2, f.tamanho());
  TEST_ASSERT_EQUAL_STRING("um", f.item(0));
  f.remover("um");
  TEST_ASSERT_EQUAL_STRING("dois", f.item(0));
  f.remover("que nao esta");
  TEST_ASSERT_EQUAL(1, f.tamanho());
}

void test_cheia_perde_o_mais_antigo() {
  FilaAlertas f;
  char texto[8];
  for (int i = 0; i < FilaAlertas::CAPACIDADE + 2; i++) {
    snprintf(texto, sizeof(texto), "a%d", i);
    f.por(texto);
  }
  TEST_ASSERT_EQUAL(FilaAlertas::CAPACIDADE, f.tamanho());
  TEST_ASSERT_EQUAL_STRING("a2", f.item(0));
}

void test_texto_comprido_e_cortado_e_ainda_sai_da_fila() {
  FilaAlertas f;
  char longo[200];
  memset(longo, 'x', sizeof(longo));
  longo[sizeof(longo) - 1] = 0;
  f.por(longo);
  f.por(longo);
  TEST_ASSERT_EQUAL(1, f.tamanho());
  TEST_ASSERT_EQUAL(FilaAlertas::TAMANHO - 1, strlen(f.item(0)));
  f.remover(longo);
  TEST_ASSERT_EQUAL(0, f.tamanho());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_guarda_na_ordem_e_ignora_repetido);
  RUN_TEST(test_cheia_perde_o_mais_antigo);
  RUN_TEST(test_texto_comprido_e_cortado_e_ainda_sai_da_fila);
  return UNITY_END();
}
