#include "config_store.h"

#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"

static const char *NS = "modemcfg";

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
    cfg->modem_enabled = true;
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

static void load_str(nvs_handle_t nvs, const char *key, char *dst, size_t dst_len)
{
    size_t len = dst_len;
    if (nvs_get_str(nvs, key, dst, &len) != ESP_OK) {
        return;
    }
    dst[dst_len - 1] = '\0';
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
    nvs_close(nvs);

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
    return ESP_OK;
}

esp_err_t config_store_save(const app_config_t *cfg)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_str(nvs, "ap_ssid", cfg->ap_ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "ap_pass", cfg->ap_pass);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "sta_ssid", cfg->sta_ssid);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "sta_pass", cfg->sta_pass);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "apn", cfg->apn);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "modem_pin", cfg->modem_pin);
    }
    if (err == ESP_OK) {
        err = nvs_set_str(nvs, "modem_model", cfg->modem_model);
    }
    if (err == ESP_OK) {
        err = nvs_set_u8(nvs, "modem_en", cfg->modem_enabled ? 1 : 0);
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}
