#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    bool cc1101_present;
    uint8_t cc1101_partnum;
    uint8_t cc1101_version;
    bool nrf24_present;
    uint8_t nrf24_config;
    uint8_t nrf24_setup_aw;
    const char *active_radio;
} rf_detect_result_t;

esp_err_t rf_detect_init(void);
esp_err_t rf_detect_scan(rf_detect_result_t *out);
