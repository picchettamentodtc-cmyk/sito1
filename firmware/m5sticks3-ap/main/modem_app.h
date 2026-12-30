#pragma once

#include "esp_err.h"

#include "config_store.h"

esp_err_t modem_app_start(const app_config_t *cfg);
const char *modem_app_status(void);
int modem_app_rssi_dbm(void);
bool modem_app_online(void);
