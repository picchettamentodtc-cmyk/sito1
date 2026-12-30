#include "modem_app.h"

#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_modem_api.h"
#include "esp_netif.h"
#include "esp_netif_ppp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "uplink.h"

static const char *TAG = "modem-app";

/* Grove PORT.A on M5StickS3: G9 TX, G10 RX. */
#define MODEM_UART_TX_PIN  9
#define MODEM_UART_RX_PIN  10
#define MODEM_SYNC_TRIES   3
#define PPP_GOT_IP_BIT     BIT0
#define PPP_LOST_IP_BIT    BIT1

static app_config_t s_cfg;
static EventGroupHandle_t s_events;
static char s_status[24] = "spento";
static int s_rssi_dbm;
static volatile bool s_online;
static esp_modem_dce_t *s_dce;
static esp_netif_t *s_ppp_netif;
static char s_apn[CFG_APN_MAX + 1];

static void set_status(const char *status)
{
    strncpy(s_status, status, sizeof(s_status) - 1);
    s_status[sizeof(s_status) - 1] = '\0';
}

static esp_modem_dce_device_t device_from_model(const char *model)
{
    if (strcmp(model, "sim7600") == 0 || strcmp(model, "a7670") == 0) {
        return ESP_MODEM_DCE_SIM7600;
    }
    if (strcmp(model, "sim800") == 0) {
        return ESP_MODEM_DCE_SIM800;
    }
    if (strcmp(model, "bg96") == 0) {
        return ESP_MODEM_DCE_BG96;
    }
    if (strcmp(model, "sim7000") == 0) {
        return ESP_MODEM_DCE_SIM7000;
    }
    if (strcmp(model, "sim7070") == 0) {
        return ESP_MODEM_DCE_SIM7070;
    }
    return ESP_MODEM_DCE_GENERIC;
}

static void on_ip_event(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;
    if (event_id == IP_EVENT_PPP_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "PPP IP " IPSTR, IP2STR(&event->ip_info.ip));
        s_online = true;
        set_status("connesso");
        uplink_notify_ppp(true);
        if (s_events) {
            xEventGroupSetBits(s_events, PPP_GOT_IP_BIT);
        }
    } else if (event_id == IP_EVENT_PPP_LOST_IP) {
        ESP_LOGW(TAG, "PPP senza IP");
        s_online = false;
        set_status("perso");
        uplink_notify_ppp(false);
        if (s_events) {
            xEventGroupSetBits(s_events, PPP_LOST_IP_BIT);
        }
    }
}

static bool sync_modem(void)
{
    for (int i = 0; i < MODEM_SYNC_TRIES; i++) {
        if (esp_modem_sync(s_dce) == ESP_OK) {
            return true;
        }
        ESP_LOGW(TAG, "sync modem tentativo %d", i + 1);
        vTaskDelay(pdMS_TO_TICKS(400));
    }
    return false;
}

static void unlock_sim(void)
{
    bool pin_ok = false;
    if (esp_modem_read_pin(s_dce, &pin_ok) != ESP_OK) {
        return;
    }
    if (pin_ok) {
        return;
    }
    if (s_cfg.modem_pin[0] == '\0') {
        set_status("pin richiesto");
        ESP_LOGW(TAG, "SIM protetta da PIN, impostalo nella pagina di configurazione");
        return;
    }
    if (esp_modem_set_pin(s_dce, s_cfg.modem_pin) != ESP_OK) {
        set_status("pin errato");
        ESP_LOGE(TAG, "sblocco PIN fallito");
    }
}

static void read_signal(void)
{
    int rssi = 99;
    int ber = 0;
    if (esp_modem_get_signal_quality(s_dce, &rssi, &ber) == ESP_OK && rssi >= 0 && rssi <= 31) {
        s_rssi_dbm = -113 + (2 * rssi);
    }
}

static bool create_dce(void)
{
    if (s_dce != NULL) {
        return true;
    }
    strncpy(s_apn, s_cfg.apn, sizeof(s_apn) - 1);
    esp_modem_dce_config_t dce_config = ESP_MODEM_DCE_DEFAULT_CONFIG(s_apn);
    esp_netif_config_t netif_ppp_config = ESP_NETIF_DEFAULT_PPP();
    s_ppp_netif = esp_netif_new(&netif_ppp_config);
    if (s_ppp_netif == NULL) {
        set_status("errore");
        return false;
    }
    uplink_set_ppp_netif(s_ppp_netif);

    esp_modem_dte_config_t dte_config = ESP_MODEM_DTE_DEFAULT_CONFIG();
    dte_config.uart_config.tx_io_num = MODEM_UART_TX_PIN;
    dte_config.uart_config.rx_io_num = MODEM_UART_RX_PIN;
    dte_config.uart_config.rts_io_num = -1;
    dte_config.uart_config.cts_io_num = -1;
    dte_config.uart_config.flow_control = ESP_MODEM_FLOW_CONTROL_NONE;

    s_dce = esp_modem_new_dev(device_from_model(s_cfg.modem_model), &dte_config, &dce_config, s_ppp_netif);
    if (s_dce == NULL) {
        set_status("errore");
        return false;
    }
    return true;
}

static void modem_task(void *arg)
{
    (void)arg;
    int backoff_ms = 5000;

    while (1) {
        if (!s_cfg.modem_enabled) {
            set_status("spento");
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        /* Il Wi-Fi ha priorita: il modem resta in attesa finche l'uplink STA e attivo. */
        if (uplink_wifi_online()) {
            if (!s_online) {
                set_status("in attesa");
            }
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        if (!create_dce()) {
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        set_status("ricerca");
        if (esp_modem_get_mode(s_dce) != ESP_MODEM_MODE_COMMAND) {
            esp_modem_set_mode(s_dce, ESP_MODEM_MODE_COMMAND);
            vTaskDelay(pdMS_TO_TICKS(500));
        }

        if (!sync_modem()) {
            set_status("assente");
            ESP_LOGW(TAG, "nessun modem su Grove G9/G10");
            vTaskDelay(pdMS_TO_TICKS(backoff_ms));
            if (backoff_ms < 30000) {
                backoff_ms *= 2;
            }
            continue;
        }
        backoff_ms = 5000;

        set_status("comando");
        unlock_sim();
        if (strcmp(s_status, "pin richiesto") == 0 || strcmp(s_status, "pin errato") == 0) {
            vTaskDelay(pdMS_TO_TICKS(10000));
            continue;
        }

        if (esp_modem_set_apn(s_dce, s_apn) != ESP_OK) {
            ESP_LOGW(TAG, "APN non impostato, uso quello del DCE");
        }
        read_signal();

        xEventGroupClearBits(s_events, PPP_GOT_IP_BIT | PPP_LOST_IP_BIT);
        if (esp_modem_set_mode(s_dce, ESP_MODEM_MODE_DATA) != ESP_OK) {
            set_status("errore");
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        EventBits_t bits = xEventGroupWaitBits(s_events, PPP_GOT_IP_BIT, pdTRUE, pdFALSE, pdMS_TO_TICKS(45000));
        if ((bits & PPP_GOT_IP_BIT) == 0) {
            ESP_LOGW(TAG, "PPP senza IP");
            set_status("timeout");
            esp_modem_set_mode(s_dce, ESP_MODEM_MODE_COMMAND);
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        while (s_online && !uplink_wifi_online()) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }

        if (s_online && uplink_wifi_online()) {
            ESP_LOGI(TAG, "Wi-Fi disponibile, chiudo PPP");
            s_online = false;
            uplink_notify_ppp(false);
            set_status("in attesa");
        }
        esp_modem_set_mode(s_dce, ESP_MODEM_MODE_COMMAND);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

esp_err_t modem_app_start(const app_config_t *cfg)
{
    s_cfg = *cfg;
    s_events = xEventGroupCreate();
    if (s_events == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &on_ip_event, NULL));

    if (!s_cfg.modem_enabled) {
        set_status("spento");
        return ESP_OK;
    }

    set_status("avvio");
    if (xTaskCreate(modem_task, "modem", 6144, NULL, 5, NULL) != pdPASS) {
        set_status("errore");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "modem UART TX=%d RX=%d modello=%s", MODEM_UART_TX_PIN, MODEM_UART_RX_PIN, s_cfg.modem_model);
    return ESP_OK;
}

const char *modem_app_status(void)
{
    return s_status;
}

int modem_app_rssi_dbm(void)
{
    return s_rssi_dbm;
}

bool modem_app_online(void)
{
    return s_online;
}
