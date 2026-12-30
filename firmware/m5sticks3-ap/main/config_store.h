#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#define CFG_SSID_MAX   32
#define CFG_PASS_MAX   64
#define CFG_APN_MAX    64
#define CFG_PIN_MAX    8
#define CFG_MODEL_MAX  16

typedef struct {
    char ap_ssid[CFG_SSID_MAX + 1];
    char ap_pass[CFG_PASS_MAX + 1];
    char sta_ssid[CFG_SSID_MAX + 1];
    char sta_pass[CFG_PASS_MAX + 1];
    char apn[CFG_APN_MAX + 1];
    char modem_pin[CFG_PIN_MAX + 1];
    char modem_model[CFG_MODEL_MAX + 1];
    bool modem_enabled;
} app_config_t;

esp_err_t config_store_load(app_config_t *cfg);
esp_err_t config_store_save(const app_config_t *cfg);
void config_store_defaults(app_config_t *cfg);
bool config_model_supported(const char *model);
