// SABIÁ - porta de entrada para acesso de longe (ESP32-C3 Super Mini).
//
// Entra no Wi-Fi da casa e no Tailscale. Quem abre o endereço Tailscale deste
// aparelho é repassado, byte a byte, para a página do Sabiá. Só o Sabiá fica
// acessível: o resto da rede não é repassado.
//
// Configuração: sem nada gravado, cria a rede "SabiaPorta" (senha sabia1234) e
// o formulário fica em http://192.168.4.1. Segurar o BOOT por 3 s apaga tudo.
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "tailtiny.h"

static const char *TAG = "porta";
#define BOTAO_BOOT GPIO_NUM_9
#define MAX_CONEXOES 4
#define PARADO_S 30                 // conexão sem tráfego é fechada
#define SEM_TAILSCALE_REINICIA_S 900
#define POTENCIA_WIFI 34            // 8,5 dBm: o Super Mini falha com potência máxima

static struct { char wifi[33], senha[65], chave[128], sabia[16]; } cfg;
static volatile bool wifiOk = false;
static tailtiny_t *ts = NULL;
static SemaphoreHandle_t vagas;

// ---------------------------------------------------------------- ajustes
static void lerCampo(nvs_handle_t h, const char *nome, char *dst, size_t tam) {
    size_t n = tam;
    if (nvs_get_str(h, nome, dst, &n) != ESP_OK) dst[0] = '\0';
}

static bool lerAjustes(void) {
    nvs_handle_t h;
    if (nvs_open("porta", NVS_READONLY, &h) != ESP_OK) return false;
    lerCampo(h, "wifi", cfg.wifi, sizeof(cfg.wifi));
    lerCampo(h, "senha", cfg.senha, sizeof(cfg.senha));
    lerCampo(h, "chave", cfg.chave, sizeof(cfg.chave));
    lerCampo(h, "sabia", cfg.sabia, sizeof(cfg.sabia));
    nvs_close(h);
    return cfg.wifi[0] && cfg.chave[0] && cfg.sabia[0];
}

static void apagarAjustes(void) {
    nvs_handle_t h;
    if (nvs_open("porta", NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    tailtiny_factory_reset();
}

static void tarefaBotao(void *p) {
    int vezes = 0;
    for (;;) {
        vezes = gpio_get_level(BOTAO_BOOT) == 0 ? vezes + 1 : 0;
        if (vezes >= 30) {
            ESP_LOGW(TAG, "BOOT segurado: apagando os ajustes");
            apagarAjustes();
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

// ---------------------------------------------------------------- formulário
static const char FORMULARIO[] =
    "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
    "<title>Sabi&aacute; - porta</title><style>body{font-family:sans-serif;max-width:420px;margin:auto;padding:16px}"
    "input,button{width:100%;box-sizing:border-box;padding:10px;margin:4px 0 14px;font-size:16px}</style>"
    "<h2>Sabi&aacute; - acesso de longe</h2><form method=post action=/salvar>"
    "Nome do Wi-Fi<input name=wifi maxlength=32 required>"
    "Senha do Wi-Fi<input name=senha type=password maxlength=64>"
    "Chave do Tailscale<input name=chave type=password maxlength=127 required placeholder=tskey-auth-...>"
    "IP do Sabi&aacute; na rede<input name=sabia maxlength=15 required placeholder=192.168.0.50>"
    "<button>Gravar</button></form>";

static void decodificar(char *s) {
    char *d = s;
    for (; *s; s++, d++) {
        if (*s == '+') *d = ' ';
        else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char h[3] = {s[1], s[2], 0};
            *d = (char)strtol(h, NULL, 16);
            s += 2;
        } else *d = *s;
    }
    *d = '\0';
}

static bool campo(const char *corpo, const char *nome, char *dst, size_t tam) {
    char bruto[400];
    if (httpd_query_key_value(corpo, nome, bruto, sizeof(bruto)) != ESP_OK) { dst[0] = 0; return false; }
    decodificar(bruto);
    if (strlen(bruto) >= tam) return false;
    strcpy(dst, bruto);
    return true;
}

static esp_err_t paginaForm(httpd_req_t *r) {
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    return httpd_resp_sendstr(r, FORMULARIO);
}

static esp_err_t salvarForm(httpd_req_t *r) {
    static char corpo[1200];
    if (r->content_len == 0 || r->content_len >= sizeof(corpo)) return httpd_resp_send_500(r);
    size_t lido = 0;
    while (lido < r->content_len) {
        int n = httpd_req_recv(r, corpo + lido, r->content_len - lido);
        if (n <= 0) return ESP_FAIL;
        lido += n;
    }
    corpo[lido] = '\0';
    struct in_addr ip;
    bool ok = campo(corpo, "wifi", cfg.wifi, sizeof(cfg.wifi)) && cfg.wifi[0];
    ok = campo(corpo, "senha", cfg.senha, sizeof(cfg.senha)) && ok;
    ok = campo(corpo, "chave", cfg.chave, sizeof(cfg.chave)) && strncmp(cfg.chave, "tskey-", 6) == 0 && ok;
    ok = campo(corpo, "sabia", cfg.sabia, sizeof(cfg.sabia)) && inet_aton(cfg.sabia, &ip) && ok;
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    if (!ok) return httpd_resp_sendstr(r, "<meta charset=utf-8>Algum campo est&aacute; errado. <a href=/>Voltar</a>");
    nvs_handle_t h;
    if (nvs_open("porta", NVS_READWRITE, &h) != ESP_OK) return httpd_resp_send_500(r);
    esp_err_t e = nvs_set_str(h, "wifi", cfg.wifi);
    if (e == ESP_OK) e = nvs_set_str(h, "senha", cfg.senha);
    if (e == ESP_OK) e = nvs_set_str(h, "chave", cfg.chave);
    if (e == ESP_OK) e = nvs_set_str(h, "sabia", cfg.sabia);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e != ESP_OK) return httpd_resp_send_500(r);
    httpd_resp_sendstr(r, "<meta charset=utf-8>Gravado. O aparelho vai reiniciar.");
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
    return ESP_OK;
}

static void modoConfiguracao(void) {
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t ini = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ini));
    wifi_config_t ap = { .ap = { .ssid = "SabiaPorta", .password = "sabia1234",
                                 .max_connection = 2, .authmode = WIFI_AUTH_WPA2_PSK } };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_max_tx_power(POTENCIA_WIFI);
    httpd_handle_t s = NULL;
    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.stack_size = 6144;
    ESP_ERROR_CHECK(httpd_start(&s, &c));
    httpd_uri_t g = { .uri = "/", .method = HTTP_GET, .handler = paginaForm };
    httpd_uri_t p = { .uri = "/salvar", .method = HTTP_POST, .handler = salvarForm };
    httpd_register_uri_handler(s, &g);
    httpd_register_uri_handler(s, &p);
    ESP_LOGW(TAG, "Modo configuracao: rede SabiaPorta, http://192.168.4.1");
}

// ---------------------------------------------------------------- repasse
static bool enviarTudo(int fd, const char *p, int n) {
    while (n > 0) {
        int k = send(fd, p, n, 0);
        if (k <= 0) return false;
        p += k;
        n -= k;
    }
    return true;
}

static void tarefaRepasse(void *arg) {
    int cliente = (int)(intptr_t)arg;
    int sabia = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in d = { .sin_family = AF_INET, .sin_port = htons(80) };
    inet_aton(cfg.sabia, &d.sin_addr);
    struct timeval limite = { .tv_sec = 10 };
    if (sabia >= 0) {
        setsockopt(sabia, SOL_SOCKET, SO_SNDTIMEO, &limite, sizeof(limite));
        setsockopt(cliente, SOL_SOCKET, SO_SNDTIMEO, &limite, sizeof(limite));
    }
    if (sabia >= 0 && connect(sabia, (struct sockaddr *)&d, sizeof(d)) == 0) {
        char bloco[1024];
        for (;;) {
            fd_set f;
            FD_ZERO(&f);
            FD_SET(cliente, &f);
            FD_SET(sabia, &f);
            struct timeval t = { .tv_sec = PARADO_S };
            if (select((cliente > sabia ? cliente : sabia) + 1, &f, NULL, NULL, &t) <= 0) break;
            if (FD_ISSET(cliente, &f)) {
                int n = recv(cliente, bloco, sizeof(bloco), 0);
                if (n <= 0 || !enviarTudo(sabia, bloco, n)) break;
            }
            if (FD_ISSET(sabia, &f)) {
                int n = recv(sabia, bloco, sizeof(bloco), 0);
                if (n <= 0 || !enviarTudo(cliente, bloco, n)) break;
            }
        }
    } else {
        ESP_LOGW(TAG, "Nao consegui falar com o Sabia em %s", cfg.sabia);
        static const char erro[] = "HTTP/1.1 502 Bad Gateway\r\nContent-Type: text/plain; charset=utf-8\r\n"
                                   "Connection: close\r\n\r\nA porta de entrada nao alcancou o Sabia.\n";
        enviarTudo(cliente, erro, sizeof(erro) - 1);
    }
    if (sabia >= 0) close(sabia);
    close(cliente);
    xSemaphoreGive(vagas);
    vTaskDelete(NULL);
}

static void tarefaServidor(void *p) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    int um = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &um, sizeof(um));
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(80), .sin_addr.s_addr = htonl(INADDR_ANY) };
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(s, 4) != 0) {
        ESP_LOGE(TAG, "Nao abriu a porta 80; reiniciando");
        vTaskDelay(pdMS_TO_TICKS(5000));
        esp_restart();
    }
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) { vTaskDelay(pdMS_TO_TICKS(200)); continue; }
        // Só atende quem chega pelo Tailscale.
        struct sockaddr_in local;
        socklen_t tam = sizeof(local);
        uint32_t vpn = tailtiny_get_vpn_ip(ts);
        if (vpn == 0 || getsockname(c, (struct sockaddr *)&local, &tam) != 0 ||
            ntohl(local.sin_addr.s_addr) != vpn || xSemaphoreTake(vagas, pdMS_TO_TICKS(5000)) != pdTRUE) {
            close(c);
            continue;
        }
        if (xTaskCreate(tarefaRepasse, "repasse", 4096, (void *)(intptr_t)c, 5, NULL) != pdPASS) {
            close(c);
            xSemaphoreGive(vagas);
        }
    }
}

// ---------------------------------------------------------------- principal
static void aoWifi(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifiOk = false;
        ESP_LOGW(TAG, "Wi-Fi caiu; tentando de novo");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "Wi-Fi conectado, IP " IPSTR, IP2STR(&e->ip_info.ip));
        wifiOk = true;
    }
}

void app_main(void) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    gpio_set_direction(BOTAO_BOOT, GPIO_MODE_INPUT);
    gpio_set_pull_mode(BOTAO_BOOT, GPIO_PULLUP_ONLY);
    xTaskCreate(tarefaBotao, "botao", 4096, NULL, 3, NULL);

    if (!lerAjustes()) {
        modoConfiguracao();
        return;
    }

    esp_netif_create_default_wifi_sta();
    wifi_init_config_t ini = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ini));
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, aoWifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, aoWifi, NULL);
    wifi_config_t sta = {0};
    memcpy(sta.sta.ssid, cfg.wifi, strnlen(cfg.wifi, sizeof(sta.sta.ssid)));
    memcpy(sta.sta.password, cfg.senha, strnlen(cfg.senha, sizeof(sta.sta.password)));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_max_tx_power(POTENCIA_WIFI);

    for (int s = 0; !wifiOk; s++) {
        if (s >= 300) esp_restart();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    tailtiny_config_t c = {
        .auth_key = cfg.chave,
        .device_name = "sabia-porta",
        .enable_derp = true,
        .enable_stun = true,
        .enable_disco = true,
        .max_peers = 8,
        .wifi_tx_power_dbm = 8,
    };
    ts = tailtiny_init(&c);
    if (ts == NULL || tailtiny_start(ts) != ESP_OK) {
        ESP_LOGE(TAG, "Tailscale nao iniciou; reiniciando");
        vTaskDelay(pdMS_TO_TICKS(10000));
        esp_restart();
    }
    vagas = xSemaphoreCreateCounting(MAX_CONEXOES, MAX_CONEXOES);
    xTaskCreate(tarefaServidor, "servidor", 4096, NULL, 5, NULL);

    int64_t ultimoOk = esp_timer_get_time();
    for (int n = 0;; n++) {
        bool ok = tailtiny_is_connected(ts);
        if (ok) ultimoOk = esp_timer_get_time();
        else if (esp_timer_get_time() - ultimoOk > SEM_TAILSCALE_REINICIA_S * 1000000LL) esp_restart();
        if (n % 6 == 0) {
            char ip[16] = "-";
            if (ok) tailtiny_ip_to_str(tailtiny_get_vpn_ip(ts), ip);
            ESP_LOGI(TAG, "Tailscale: %s  endereco: %s  memoria livre: %lu",
                     ok ? "conectado" : "sem conexao", ip, (unsigned long)esp_get_free_heap_size());
        }
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
