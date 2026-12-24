// SABIÁ - fila dos avisos que vão por e-mail
//
// Guarda os avisos até a internet voltar (logo depois de uma queda de energia a
// Starlink ainda está procurando satélite). Lógica pura, sem Arduino.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace sabia {

class FilaAlertas {
 public:
  static constexpr uint8_t CAPACIDADE = 6;
  static constexpr size_t TAMANHO = 80;

  // Texto que já está na fila é ignorado. Com a fila cheia, sai o mais antigo.
  void por(const char* texto) {
    if (texto == nullptr || texto[0] == 0 || indice(texto) < n_) return;
    if (n_ == CAPACIDADE) tirar(0);
    snprintf(itens_[n_++], TAMANHO, "%s", texto);
  }
  const char* item(uint8_t i) const { return i < n_ ? itens_[i] : nullptr; }
  // Tira o aviso enviado (a fila pode ter andado durante o envio).
  void remover(const char* texto) {
    uint8_t i = indice(texto);
    if (i < n_) tirar(i);
  }
  void limpar() { n_ = 0; }
  uint8_t tamanho() const { return n_; }

 private:
  uint8_t indice(const char* texto) const {
    uint8_t i = 0;
    while (i < n_ && strncmp(itens_[i], texto, TAMANHO - 1) != 0) i++;
    return i;
  }
  void tirar(uint8_t i) {
    for (; i + 1 < n_; i++) memcpy(itens_[i], itens_[i + 1], TAMANHO);
    n_--;
  }
  char itens_[CAPACIDADE][TAMANHO] = {};
  uint8_t n_ = 0;
};

}  // namespace sabia
