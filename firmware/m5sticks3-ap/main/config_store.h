#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define CFG_SSID_MAX    32
#define CFG_PASS_MAX    64
#define CFG_APN_MAX     64
#define CFG_PIN_MAX     8
#define CFG_MODEL_MAX   16
#define CFG_ADMIN_MAX   64
#define CFG_AUTH_MAX    12
#define CFG_NET_MAX     5
#define CFG_BLOCK_MAX   8
#define CFG_IP_MAX      16
#define CFG_BLE_NAME    24
#define CFG_RES_MAX     8

typedef struct {
    char ssid[CFG_SSID_MAX + 1];
    char pass[CFG_PASS_MAX + 1];
    uint8_t priority;
} sta_net_t;

typedef struct {
    char ap_ssid[CFG_SSID_MAX + 1];
    char ap_pass[CFG_PASS_MAX + 1];
    char sta_ssid[CFG_SSID_MAX + 1];
    char sta_pass[CFG_PASS_MAX + 1];
    char apn[CFG_APN_MAX + 1];
    char modem_pin[CFG_PIN_MAX + 1];
    char modem_model[CFG_MODEL_MAX + 1];
    char admin_pass[CFG_ADMIN_MAX + 1];
    char ap_auth[CFG_AUTH_MAX + 1];
    bool modem_enabled;
    bool ap_hidden;
    bool power_save;
    bool mod_ble;
    bool mod_firewall;
    bool mod_dnsblock;
    uint8_t ap_channel;
    uint8_t max_clients;
    uint16_t dim_s;
    uint16_t sleep_s;
    uint32_t data_limit_mb;
    uint8_t net_count;
    sta_net_t nets[CFG_NET_MAX];
    uint8_t block_count;
    uint8_t blocked[CFG_BLOCK_MAX][6];
    char ap_ip[CFG_IP_MAX];
    char ap_mask[CFG_IP_MAX];
    char dhcp_start[CFG_IP_MAX];
    char dhcp_end[CFG_IP_MAX];
    uint16_t lease_min;
    char dns1[CFG_IP_MAX];
    char dns2[CFG_IP_MAX];
    uint8_t dns_mode; /* 0 inoltro, 1 upstream, 2 personalizzati */
    bool sta_static;
    char sta_ip[CFG_IP_MAX];
    char sta_gw[CFG_IP_MAX];
    char sta_mask[CFG_IP_MAX];
    char sta_dns[CFG_IP_MAX];
    uint8_t res_count;
    uint8_t res_mac[CFG_RES_MAX][6];
    char res_ip[CFG_RES_MAX][CFG_IP_MAX];
    char ble_name[CFG_BLE_NAME + 1];
    bool ble_enabled;
    bool ble_pin_on;
    char ble_pin[7];
} app_config_t;

bool config_parse_ip(const char *text, uint32_t *host_order);
void config_format_ip(uint32_t host_order, char *out, size_t out_len);

esp_err_t config_store_load(app_config_t *cfg);
esp_err_t config_store_save(const app_config_t *cfg);
esp_err_t config_store_factory_reset(void);
void config_store_defaults(app_config_t *cfg);
bool config_model_supported(const char *model);
bool config_auth_supported(const char *auth);
void config_sync_primary_sta(app_config_t *cfg);
bool config_mac_blocked(const app_config_t *cfg, const uint8_t mac[6]);
bool config_block_mac(app_config_t *cfg, const uint8_t mac[6]);
bool config_unblock_mac(app_config_t *cfg, const uint8_t mac[6]);
