#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include "config_store.h"

#define UPLINK_AP_MAX_STA 4
#define UPLINK_SCAN_MAX   16

typedef struct {
    char ssid[33];
    int8_t rssi;
    wifi_auth_mode_t auth;
} uplink_scan_ap_t;

esp_err_t uplink_start(const app_config_t *cfg);
void uplink_set_ppp_netif(esp_netif_t *ppp);
void uplink_notify_ppp(bool online);
bool uplink_online(void);
bool uplink_wifi_online(void);
bool uplink_ppp_online(void);
int uplink_client_count(void);
int uplink_wifi_rssi(void);
const char *uplink_wifi_ssid(void);
const char *uplink_status_it(void);
const char *uplink_kind_it(void);
esp_netif_t *uplink_ap_netif(void);
esp_netif_t *uplink_wan_netif(void);
void uplink_refresh_dns_offer(void);
esp_err_t uplink_scan(uplink_scan_ap_t *out, uint16_t *count);
const char *uplink_auth_it(wifi_auth_mode_t auth);
