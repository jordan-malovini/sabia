// SABIÁ - firmware novo em teste.
//
// O Arduino aprova o firmware novo assim que ele liga, e aí um que dê erro fica
// reiniciando sem parar, até alguém gravar outro pelo cabo. Aqui a aprovação
// espera: se o novo reiniciar (erro, watchdog ou falta de energia) antes dela, o
// bootloader volta sozinho para o anterior.

#include <Arduino.h>
#include <esp_ota_ops.h>

#include "sistema.h"

// Troca a resposta padrão do Arduino (a função dele é "fraca"). Precisa ser extern "C".
extern "C" bool verifyRollbackLater() { return true; }

namespace sabia {

bool firmwareEmTeste() {
  esp_ota_img_states_t estado;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &estado) == ESP_OK && estado == ESP_OTA_IMG_PENDING_VERIFY;
}

bool firmwareConfirmar() { return firmwareEmTeste() && esp_ota_mark_app_valid_cancel_rollback() == ESP_OK; }

bool firmwareVoltou() { return esp_ota_get_last_invalid_partition() != nullptr; }

}  // namespace sabia
