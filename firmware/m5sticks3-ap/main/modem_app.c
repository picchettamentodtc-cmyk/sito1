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

static const char *TAG = "modem-app";

/* Grove PORT.A on M5StickS3: G9 TX, G10 RX. */
#define MODEM_UART_TX_PIN  9
#define MODEM_UART_RX_PIN  10
#define MODEM_APN          "internet"
#define MODEM_SYNC_TRIES   3

static const int PPP_GOT_IP_BIT = BIT0;
static EventGroupHandle_t s_events;
static char s_status[24] = "spento";
static esp_modem_dce_t *s_dce;

esp_err_t esp_modem_sync(esp_modem_dce_t *dce);

static void on_ip_event(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_id == IP_EVENT_PPP_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "PPP IP " IPSTR, IP2STR(&event->ip_info.ip));
        snprintf(s_status, sizeof(s_status), "ppp");
        if (s_events) {
            xEventGroupSetBits(s_events, PPP_GOT_IP_BIT);
        }
    } else if (event_id == IP_EVENT_PPP_LOST_IP) {
        ESP_LOGW(TAG, "PPP lost IP");
        snprintf(s_status, sizeof(s_status), "perso");
    }
}

static void modem_task(void *arg)
{
    snprintf(s_status, sizeof(s_status), "uart");

    bool synced = false;
    for (int i = 0; i < MODEM_SYNC_TRIES; i++) {
        if (esp_modem_sync(s_dce) == ESP_OK) {
            synced = true;
            break;
        }
        ESP_LOGW(TAG, "modem sync retry %d", i + 1);
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    if (!synced) {
        ESP_LOGW(TAG, "nessun modem su Grove G9/G10, AP e BLE restano attivi");
        snprintf(s_status, sizeof(s_status), "assente");
        vTaskDelete(NULL);
        return;
    }

    snprintf(s_status, sizeof(s_status), "comando");
    if (esp_modem_set_mode(s_dce, ESP_MODEM_MODE_DATA) != ESP_OK) {
        ESP_LOGE(TAG, "passaggio a PPP fallito");
        snprintf(s_status, sizeof(s_status), "errore");
        vTaskDelete(NULL);
        return;
    }

    EventBits_t bits = xEventGroupWaitBits(s_events, PPP_GOT_IP_BIT, pdFALSE, pdFALSE, pdMS_TO_TICKS(30000));
    if ((bits & PPP_GOT_IP_BIT) == 0) {
        ESP_LOGW(TAG, "PPP senza IP");
        snprintf(s_status, sizeof(s_status), "timeout");
    }
    vTaskDelete(NULL);
}

esp_err_t modem_app_start(void)
{
    s_events = xEventGroupCreate();
    if (s_events == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &on_ip_event, NULL));

    esp_modem_dce_config_t dce_config = ESP_MODEM_DCE_DEFAULT_CONFIG(MODEM_APN);
    esp_netif_config_t netif_ppp_config = ESP_NETIF_DEFAULT_PPP();
    esp_netif_t *ppp_netif = esp_netif_new(&netif_ppp_config);
    if (ppp_netif == NULL) {
        snprintf(s_status, sizeof(s_status), "errore");
        return ESP_FAIL;
    }

    esp_modem_dte_config_t dte_config = ESP_MODEM_DTE_DEFAULT_CONFIG();
    dte_config.uart_config.tx_io_num = MODEM_UART_TX_PIN;
    dte_config.uart_config.rx_io_num = MODEM_UART_RX_PIN;
    dte_config.uart_config.rts_io_num = -1;
    dte_config.uart_config.cts_io_num = -1;
    dte_config.uart_config.flow_control = ESP_MODEM_FLOW_CONTROL_NONE;

    s_dce = esp_modem_new(&dte_config, &dce_config, ppp_netif);
    if (s_dce == NULL) {
        snprintf(s_status, sizeof(s_status), "errore");
        return ESP_FAIL;
    }

    snprintf(s_status, sizeof(s_status), "avvio");
    xTaskCreate(modem_task, "modem", 6144, NULL, 5, NULL);
    ESP_LOGI(TAG, "esp_modem UART1 TX=%d RX=%d APN=%s", MODEM_UART_TX_PIN, MODEM_UART_RX_PIN, MODEM_APN);
    return ESP_OK;
}

const char *modem_app_status(void)
{
    return s_status;
}
