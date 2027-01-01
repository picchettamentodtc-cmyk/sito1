#include "config_store.h"

#include <stdio.h>
#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"

static const char *NS = "modemcfg";
static const char *BLOB = "cfgv2";

static const char *const k_models[] = {
    "generico", "sim7600", "a7670", "sim800", "bg96", "sim7000", "sim7070",
};

void config_store_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    strncpy(cfg->ap_ssid, "M5StickS3-AP", sizeof(cfg->ap_ssid) - 1);
    strncpy(cfg->ap_pass, "m5sticks3", sizeof(cfg->ap_pass) - 1);
    strncpy(cfg->apn, "internet", sizeof(cfg->apn) - 1);
    strncpy(cfg->modem_model, "generico", sizeof(cfg->modem_model) - 1);
    strncpy(cfg->ap_auth, "wpa2", sizeof(cfg->ap_auth) - 1);
    cfg->modem_enabled = true;
    cfg->mod_ble = true;
    cfg->mod_firewall = true;
    cfg->mod_dnsblock = true;
    cfg->ap_channel = 1;
    cfg->max_clients = 4;
    cfg->dim_s = 30;
    cfg->sleep_s = 120;
    strncpy(cfg->ap_ip, "192.168.4.1", sizeof(cfg->ap_ip) - 1);
    strncpy(cfg->ap_mask, "255.255.255.0", sizeof(cfg->ap_mask) - 1);
    strncpy(cfg->dhcp_start, "192.168.4.2", sizeof(cfg->dhcp_start) - 1);
    strncpy(cfg->dhcp_end, "192.168.4.20", sizeof(cfg->dhcp_end) - 1);
    cfg->lease_min = 120;
    cfg->dns_mode = 0;
    strncpy(cfg->sta_mask, "255.255.255.0", sizeof(cfg->sta_mask) - 1);
    strncpy(cfg->ble_name, "M5StickS3", sizeof(cfg->ble_name) - 1);
    cfg->ble_enabled = true;
    strncpy(cfg->ble_pin, "123456", sizeof(cfg->ble_pin) - 1);
}

bool config_parse_ip(const char *text, uint32_t *host_order)
{
    unsigned a, b, c, d;
    if (text == NULL || sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) {
        return false;
    }
    if (a > 255 || b > 255 || c > 255 || d > 255) {
        return false;
    }
    if (host_order) {
        *host_order = (a << 24) | (b << 16) | (c << 8) | d;
    }
    return true;
}

void config_format_ip(uint32_t host_order, char *out, size_t out_len)
{
    snprintf(out, out_len, "%u.%u.%u.%u",
             (unsigned)((host_order >> 24) & 255),
             (unsigned)((host_order >> 16) & 255),
             (unsigned)((host_order >> 8) & 255),
             (unsigned)(host_order & 255));
}

bool config_model_supported(const char *model)
{
    if (model == NULL) {
        return false;
    }
    for (size_t i = 0; i < sizeof(k_models) / sizeof(k_models[0]); i++) {
        if (strcmp(model, k_models[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool config_auth_supported(const char *auth)
{
    return auth && (strcmp(auth, "wpa2") == 0 || strcmp(auth, "wpa3") == 0 || strcmp(auth, "wpa2wpa3") == 0);
}

void config_sync_primary_sta(app_config_t *cfg)
{
    if (cfg->net_count == 0) {
        return;
    }
    uint8_t best = 0;
    for (uint8_t i = 1; i < cfg->net_count; i++) {
        if (cfg->nets[i].priority < cfg->nets[best].priority) {
            best = i;
        }
    }
    strncpy(cfg->sta_ssid, cfg->nets[best].ssid, sizeof(cfg->sta_ssid) - 1);
    strncpy(cfg->sta_pass, cfg->nets[best].pass, sizeof(cfg->sta_pass) - 1);
}

static void sanitize(app_config_t *cfg)
{
    if (cfg->ap_ssid[0] == '\0') {
        strncpy(cfg->ap_ssid, "M5StickS3-AP", sizeof(cfg->ap_ssid) - 1);
    }
    if (strlen(cfg->ap_pass) < 8) {
        strncpy(cfg->ap_pass, "m5sticks3", sizeof(cfg->ap_pass) - 1);
    }
    if (cfg->apn[0] == '\0') {
        strncpy(cfg->apn, "internet", sizeof(cfg->apn) - 1);
    }
    if (!config_model_supported(cfg->modem_model)) {
        strncpy(cfg->modem_model, "generico", sizeof(cfg->modem_model) - 1);
    }
    if (!config_auth_supported(cfg->ap_auth)) {
        strncpy(cfg->ap_auth, "wpa2", sizeof(cfg->ap_auth) - 1);
    }
    if (cfg->ap_channel < 1 || cfg->ap_channel > 13) {
        cfg->ap_channel = 1;
    }
    if (cfg->max_clients < 1 || cfg->max_clients > 8) {
        cfg->max_clients = 4;
    }
    if (cfg->dim_s > 3600) {
        cfg->dim_s = 30;
    }
    if (cfg->sleep_s > 7200) {
        cfg->sleep_s = 120;
    }
    if (cfg->net_count > CFG_NET_MAX) {
        cfg->net_count = CFG_NET_MAX;
    }
    if (cfg->block_count > CFG_BLOCK_MAX) {
        cfg->block_count = CFG_BLOCK_MAX;
    }
    if (!config_parse_ip(cfg->ap_ip, NULL)) {
        strncpy(cfg->ap_ip, "192.168.4.1", sizeof(cfg->ap_ip) - 1);
    }
    if (!config_parse_ip(cfg->ap_mask, NULL)) {
        strncpy(cfg->ap_mask, "255.255.255.0", sizeof(cfg->ap_mask) - 1);
    }
    if (!config_parse_ip(cfg->dhcp_start, NULL) || !config_parse_ip(cfg->dhcp_end, NULL)) {
        strncpy(cfg->dhcp_start, "192.168.4.2", sizeof(cfg->dhcp_start) - 1);
        strncpy(cfg->dhcp_end, "192.168.4.20", sizeof(cfg->dhcp_end) - 1);
    }
    if (cfg->lease_min < 2 || cfg->lease_min > 10080) {
        cfg->lease_min = 120;
    }
    if (cfg->dns_mode > 2) {
        cfg->dns_mode = 0;
    }
    if (cfg->res_count > CFG_RES_MAX) {
        cfg->res_count = CFG_RES_MAX;
    }
    if (cfg->ble_name[0] == '\0') {
        strncpy(cfg->ble_name, "M5StickS3", sizeof(cfg->ble_name) - 1);
    }
    if (strlen(cfg->ble_pin) != 6) {
        strncpy(cfg->ble_pin, "123456", sizeof(cfg->ble_pin) - 1);
    }
    config_sync_primary_sta(cfg);
}

static void load_str(nvs_handle_t nvs, const char *key, char *dst, size_t dst_len)
{
    size_t len = dst_len;
    if (nvs_get_str(nvs, key, dst, &len) != ESP_OK) {
        return;
    }
    dst[dst_len - 1] = '\0';
}

static void migrate_legacy(nvs_handle_t nvs, app_config_t *cfg)
{
    load_str(nvs, "ap_ssid", cfg->ap_ssid, sizeof(cfg->ap_ssid));
    load_str(nvs, "ap_pass", cfg->ap_pass, sizeof(cfg->ap_pass));
    load_str(nvs, "sta_ssid", cfg->sta_ssid, sizeof(cfg->sta_ssid));
    load_str(nvs, "sta_pass", cfg->sta_pass, sizeof(cfg->sta_pass));
    load_str(nvs, "apn", cfg->apn, sizeof(cfg->apn));
    load_str(nvs, "modem_pin", cfg->modem_pin, sizeof(cfg->modem_pin));
    load_str(nvs, "modem_model", cfg->modem_model, sizeof(cfg->modem_model));
    uint8_t enabled = 1;
    if (nvs_get_u8(nvs, "modem_en", &enabled) == ESP_OK) {
        cfg->modem_enabled = enabled != 0;
    }
    if (cfg->sta_ssid[0] != '\0') {
        cfg->net_count = 1;
        strncpy(cfg->nets[0].ssid, cfg->sta_ssid, sizeof(cfg->nets[0].ssid) - 1);
        strncpy(cfg->nets[0].pass, cfg->sta_pass, sizeof(cfg->nets[0].pass) - 1);
        cfg->nets[0].priority = 1;
    }
}

esp_err_t config_store_load(app_config_t *cfg)
{
    config_store_defaults(cfg);

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (err != ESP_OK) {
        return err;
    }

    size_t len = sizeof(*cfg);
    app_config_t loaded;
    if (nvs_get_blob(nvs, BLOB, &loaded, &len) == ESP_OK && len == sizeof(*cfg)) {
        *cfg = loaded;
    } else {
        migrate_legacy(nvs, cfg);
    }
    nvs_close(nvs);
    sanitize(cfg);
    return ESP_OK;
}

esp_err_t config_store_save(const app_config_t *cfg)
{
    app_config_t copy = *cfg;
    sanitize(&copy);

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(nvs, BLOB, &copy, sizeof(copy));
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

esp_err_t config_store_factory_reset(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_erase_all(nvs);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);

    nvs_handle_t stats;
    if (nvs_open("modemstat", NVS_READWRITE, &stats) == ESP_OK) {
        nvs_erase_all(stats);
        nvs_commit(stats);
        nvs_close(stats);
    }
    return err;
}

bool config_mac_blocked(const app_config_t *cfg, const uint8_t mac[6])
{
    for (uint8_t i = 0; i < cfg->block_count; i++) {
        if (memcmp(cfg->blocked[i], mac, 6) == 0) {
            return true;
        }
    }
    return false;
}

bool config_block_mac(app_config_t *cfg, const uint8_t mac[6])
{
    if (config_mac_blocked(cfg, mac)) {
        return true;
    }
    if (cfg->block_count >= CFG_BLOCK_MAX) {
        return false;
    }
    memcpy(cfg->blocked[cfg->block_count++], mac, 6);
    return true;
}

bool config_unblock_mac(app_config_t *cfg, const uint8_t mac[6])
{
    for (uint8_t i = 0; i < cfg->block_count; i++) {
        if (memcmp(cfg->blocked[i], mac, 6) == 0) {
            memmove(cfg->blocked[i], cfg->blocked[i + 1], (size_t)(cfg->block_count - i - 1) * 6);
            cfg->block_count--;
            return true;
        }
    }
    return false;
}
