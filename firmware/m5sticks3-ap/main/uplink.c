#include "uplink.h"

#include <stdio.h>
#include <string.h>

#include "dns_fwd.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/inet.h"

static const char *TAG = "uplink";

#define AP_CHANNEL_DEFAULT 1
#define STA_GOT_IP_BIT     BIT0
#define STA_RECONNECT_BIT  BIT1

static app_config_t s_cfg;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static esp_netif_t *s_ppp_netif;
static EventGroupHandle_t s_events;
static SemaphoreHandle_t s_lock;
static volatile bool s_wifi_online;
static volatile bool s_ppp_online;
static volatile int s_sta_count;
static volatile int s_rssi;
static char s_status[32] = "avvio";
static char s_kind[16] = "nessuno";
static int s_retry_delay_ms = 2000;
static bool s_napt_on;

static uint32_t dns_from_netif(esp_netif_t *netif)
{
    if (netif == NULL) {
        return 0;
    }
    esp_netif_dns_info_t dns = {0};
    if (esp_netif_get_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns) != ESP_OK) {
        return 0;
    }
    if (dns.ip.type != ESP_IPADDR_TYPE_V4 || dns.ip.u_addr.ip4.addr == 0) {
        return 0;
    }
    return ntohl(dns.ip.u_addr.ip4.addr);
}

static void offer_ap_dns(void)
{
    if (s_ap_netif == NULL) {
        return;
    }
    esp_netif_dns_info_t dns = {0};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = ESP_IP4TOADDR(192, 168, 4, 1);
    uint8_t offer = 0x02;
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_stop(s_ap_netif));
    ESP_ERROR_CHECK_WITHOUT_ABORT(
        esp_netif_dhcps_option(s_ap_netif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer)));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_set_dns_info(s_ap_netif, ESP_NETIF_DNS_MAIN, &dns));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_start(s_ap_netif));
}

static void refresh_route_locked(void)
{
    bool online = false;
    uint32_t dns = 0;
    esp_netif_t *def = s_ap_netif;

    if (s_wifi_online) {
        online = true;
        def = s_sta_netif;
        dns = dns_from_netif(s_sta_netif);
        strncpy(s_kind, "wifi", sizeof(s_kind) - 1);
        strncpy(s_status, "wifi connesso", sizeof(s_status) - 1);
    } else if (s_ppp_online) {
        online = true;
        def = s_ppp_netif;
        dns = dns_from_netif(s_ppp_netif);
        strncpy(s_kind, "modem", sizeof(s_kind) - 1);
        strncpy(s_status, "modem connesso", sizeof(s_status) - 1);
    } else if (s_cfg.sta_ssid[0] != '\0') {
        strncpy(s_kind, "wifi", sizeof(s_kind) - 1);
        strncpy(s_status, "wifi in corso", sizeof(s_status) - 1);
    } else if (s_cfg.modem_enabled) {
        strncpy(s_kind, "modem", sizeof(s_kind) - 1);
        strncpy(s_status, "in attesa", sizeof(s_status) - 1);
    } else {
        strncpy(s_kind, "nessuno", sizeof(s_kind) - 1);
        strncpy(s_status, "assente", sizeof(s_status) - 1);
    }

    if (dns == 0 && online) {
        dns = 0x01010101; /* 1.1.1.1 se l'uplink non ha passato un DNS */
    }

    if (def != NULL) {
        esp_netif_set_default_netif(def);
    }
    if (s_ap_netif != NULL && !s_napt_on) {
        if (esp_netif_napt_enable(s_ap_netif) == ESP_OK) {
            s_napt_on = true;
            ESP_LOGI(TAG, "NAPT attivo sull'hotspot");
        } else {
            ESP_LOGE(TAG, "NAPT non disponibile");
        }
    }
    dns_fwd_set_upstream(online, online ? dns : 0);
}

static void refresh_route(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    refresh_route_locked();
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "client connesso aid=%d", event->aid);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)event_data;
        ESP_LOGI(TAG, "client uscito aid=%d", event->aid);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        if (s_cfg.sta_ssid[0] != '\0') {
            esp_wifi_connect();
        }
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_wifi_online = false;
        s_rssi = 0;
        ESP_LOGW(TAG, "uplink Wi-Fi perso");
        refresh_route();
        if (s_cfg.sta_ssid[0] != '\0' && s_events) {
            xEventGroupSetBits(s_events, STA_RECONNECT_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "uplink Wi-Fi IP " IPSTR, IP2STR(&event->ip_info.ip));
        s_wifi_online = true;
        s_retry_delay_ms = 2000;
        wifi_ap_record_t ap = {0};
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            s_rssi = ap.rssi;
        }
        if (s_events) {
            xEventGroupSetBits(s_events, STA_GOT_IP_BIT);
        }
        refresh_route();
    }

    wifi_sta_list_t sta_list;
    if (esp_wifi_ap_get_sta_list(&sta_list) == ESP_OK) {
        s_sta_count = sta_list.num;
    }
}

static void reconnect_task(void *arg)
{
    (void)arg;
    while (1) {
        xEventGroupWaitBits(s_events, STA_RECONNECT_BIT, pdTRUE, pdFALSE, portMAX_DELAY);
        if (s_cfg.sta_ssid[0] == '\0' || s_wifi_online) {
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(s_retry_delay_ms));
        if (s_wifi_online || s_cfg.sta_ssid[0] == '\0') {
            continue;
        }
        ESP_LOGI(TAG, "riconnessione uplink Wi-Fi tra %d ms", s_retry_delay_ms);
        esp_wifi_connect();
        if (s_retry_delay_ms < 30000) {
            s_retry_delay_ms *= 2;
            if (s_retry_delay_ms > 30000) {
                s_retry_delay_ms = 30000;
            }
        }
    }
}

static void apply_ap_config(void)
{
    wifi_config_t ap = {0};
    strncpy((char *)ap.ap.ssid, s_cfg.ap_ssid, sizeof(ap.ap.ssid) - 1);
    ap.ap.ssid_len = strlen(s_cfg.ap_ssid);
    strncpy((char *)ap.ap.password, s_cfg.ap_pass, sizeof(ap.ap.password) - 1);
    ap.ap.channel = AP_CHANNEL_DEFAULT;
    ap.ap.max_connection = UPLINK_AP_MAX_STA;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.pmf_cfg.required = false;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
}

static void apply_sta_config(void)
{
    wifi_config_t sta = {0};
    if (s_cfg.sta_ssid[0] != '\0') {
        strncpy((char *)sta.sta.ssid, s_cfg.sta_ssid, sizeof(sta.sta.ssid) - 1);
        strncpy((char *)sta.sta.password, s_cfg.sta_pass, sizeof(sta.sta.password) - 1);
        sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
        sta.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
        sta.sta.failure_retry_cnt = 3;
    }
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
}

esp_err_t uplink_start(const app_config_t *cfg)
{
    s_cfg = *cfg;
    s_lock = xSemaphoreCreateMutex();
    s_events = xEventGroupCreate();
    if (s_lock == NULL || s_events == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t wifi_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wifi_cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    apply_ap_config();
    apply_sta_config();
    ESP_ERROR_CHECK(esp_wifi_start());
    offer_ap_dns();
    refresh_route();

    xTaskCreate(reconnect_task, "sta_reconn", 3072, NULL, 4, NULL);
    ESP_LOGI(TAG, "hotspot SSID:%s uplink:%s", s_cfg.ap_ssid,
             s_cfg.sta_ssid[0] ? s_cfg.sta_ssid : "(nessuno)");
    return ESP_OK;
}

void uplink_set_ppp_netif(esp_netif_t *ppp)
{
    s_ppp_netif = ppp;
}

void uplink_notify_ppp(bool online)
{
    s_ppp_online = online;
    refresh_route();
}

bool uplink_online(void)
{
    return s_wifi_online || s_ppp_online;
}

bool uplink_wifi_online(void)
{
    return s_wifi_online;
}

bool uplink_ppp_online(void)
{
    return s_ppp_online;
}

int uplink_client_count(void)
{
    wifi_sta_list_t sta_list;
    if (esp_wifi_ap_get_sta_list(&sta_list) == ESP_OK) {
        s_sta_count = sta_list.num;
    }
    return s_sta_count;
}

int uplink_wifi_rssi(void)
{
    if (!s_wifi_online) {
        return 0;
    }
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        s_rssi = ap.rssi;
    }
    return s_rssi;
}

const char *uplink_wifi_ssid(void)
{
    return s_cfg.sta_ssid;
}

const char *uplink_status_it(void)
{
    return s_status;
}

const char *uplink_kind_it(void)
{
    return s_kind;
}

esp_netif_t *uplink_ap_netif(void)
{
    return s_ap_netif;
}

esp_err_t uplink_scan(uplink_scan_ap_t *out, uint16_t *count)
{
    if (out == NULL || count == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    wifi_scan_config_t scan = {
        .show_hidden = false,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
    };
    esp_err_t err = esp_wifi_scan_start(&scan, true);
    if (err != ESP_OK) {
        return err;
    }

    uint16_t found = 0;
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_scan_get_ap_num(&found));
    if (found > UPLINK_SCAN_MAX) {
        found = UPLINK_SCAN_MAX;
    }
    wifi_ap_record_t records[UPLINK_SCAN_MAX];
    uint16_t n = found;
    err = esp_wifi_scan_get_ap_records(&n, records);
    if (err != ESP_OK) {
        *count = 0;
        return err;
    }

    for (uint16_t i = 0; i < n; i++) {
        memset(&out[i], 0, sizeof(out[i]));
        strncpy(out[i].ssid, (const char *)records[i].ssid, sizeof(out[i].ssid) - 1);
        out[i].rssi = records[i].rssi;
        out[i].auth = records[i].authmode;
    }
    *count = n;
    return ESP_OK;
}

const char *uplink_auth_it(wifi_auth_mode_t auth)
{
    switch (auth) {
    case WIFI_AUTH_OPEN:
        return "aperta";
    case WIFI_AUTH_WEP:
        return "WEP";
    case WIFI_AUTH_WPA_PSK:
        return "WPA";
    case WIFI_AUTH_WPA2_PSK:
        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:
        return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK:
        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return "WPA2/WPA3";
    default:
        return "protetta";
    }
}
