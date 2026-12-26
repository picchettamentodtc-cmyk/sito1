#pragma once

#include <stdbool.h>

#include "esp_err.h"

typedef enum {
    BOARD_STICKC_PLUS = 0,
    BOARD_STICKC_PLUS2 = 1,
} board_model_t;

esp_err_t board_init(void);
board_model_t board_model(void);
const char *board_name(void);
int board_lcd_dc_pin(void);
int board_lcd_rst_pin(void);
void board_backlight(bool on);
