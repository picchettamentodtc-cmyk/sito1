#pragma once

#include "esp_err.h"

#include "config_store.h"

void ble_app_set_config(app_config_t *cfg);
esp_err_t ble_app_start(void);
const char *ble_app_status(void);
const char *ble_app_passkey(void);
