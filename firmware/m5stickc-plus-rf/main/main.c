/*
 * Rilevamento Stick RF 2in1 su M5StickC Plus / Plus2.
 *
 * Il modulo monta CC1101 e NRF24 sullo stesso bus SPI. Lo switch fisico
 * seleziona la radio. Il firmware legge solo gli identificativi dei chip
 * e mostra lo stato sul display.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "board.h"
#include "font5x7.h"
#include "rf_detect.h"

static const char *TAG = "stick-rf";

#define LCD_HOST           SPI2_HOST
#define LCD_H_RES          135
#define LCD_V_RES          240
#define LCD_PIN_MOSI       15
#define LCD_PIN_SCLK       13
#define LCD_PIN_CS         5
#define LCD_PIXEL_CLOCK_HZ (40 * 1000 * 1000)

#define BTN_A              37
#define BTN_B              39

#define COLOR_BG           0x0000
#define COLOR_FG           0xFFFF
#define COLOR_ACCENT       0x07E0
#define COLOR_MUTED        0x8410
#define COLOR_BAR          0x001F
#define COLOR_WARN         0xFD20

static esp_lcd_panel_handle_t s_panel;
static rf_detect_result_t s_rf;

static uint16_t rgb565_be(uint16_t color)
{
    return (uint16_t)((color << 8) | (color >> 8));
}

static void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > LCD_H_RES) {
        w = LCD_H_RES - x;
    }
    if (y + h > LCD_V_RES) {
        h = LCD_V_RES - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }

    uint16_t pixel = rgb565_be(color);
    uint16_t *line = heap_caps_malloc((size_t)w * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (line == NULL) {
        return;
    }
    for (int i = 0; i < w; i++) {
        line[i] = pixel;
    }
    for (int row = 0; row < h; row++) {
        esp_lcd_panel_draw_bitmap(s_panel, x, y + row, x + w, y + row + 1, line);
    }
    free(line);
}

static void lcd_draw_char(int x, int y, char c, uint16_t fg, uint16_t bg, int scale)
{
    if (c < 32 || c > 126) {
        c = '?';
    }
    const uint8_t *glyph = FONT5X7[c - 32];
    uint16_t fg_be = rgb565_be(fg);
    uint16_t bg_be = rgb565_be(bg);
    int gw = 6 * scale;
    int gh = 8 * scale;
    uint16_t *buf = heap_caps_malloc((size_t)gw * (size_t)gh * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (buf == NULL) {
        return;
    }

    for (int row = 0; row < gh; row++) {
        int src_row = row / scale;
        for (int col = 0; col < gw; col++) {
            int src_col = col / scale;
            bool on = false;
            if (src_col < 5 && src_row < 7) {
                on = (glyph[src_col] >> src_row) & 0x01;
            }
            buf[row * gw + col] = on ? fg_be : bg_be;
        }
    }
    if (x + gw > LCD_H_RES) {
        gw = LCD_H_RES - x;
    }
    if (y + gh > LCD_V_RES) {
        gh = LCD_V_RES - y;
    }
    if (gw > 0 && gh > 0 && x >= 0 && y >= 0) {
        esp_lcd_panel_draw_bitmap(s_panel, x, y, x + gw, y + gh, buf);
    }
    free(buf);
}

static void lcd_draw_text(int x, int y, const char *text, uint16_t fg, uint16_t bg, int scale)
{
    int cursor = x;
    int step = 6 * scale;
    while (*text) {
        if (cursor + 5 * scale > LCD_H_RES) {
            break;
        }
        lcd_draw_char(cursor, y, *text, fg, bg, scale);
        cursor += step;
        text++;
    }
}

static void lcd_init(void)
{
    spi_bus_config_t buscfg = {
        .sclk_io_num = LCD_PIN_SCLK,
        .mosi_io_num = LCD_PIN_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * 16 * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(LCD_HOST, &buscfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = board_lcd_dc_pin(),
        .cs_gpio_num = LCD_PIN_CS,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io_handle));

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = board_lcd_rst_pin(),
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_config, &s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel, 52, 40));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));

    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    board_backlight(true);
}

static void lcd_show_status(void)
{
    char line[24];
    uint16_t radio_color = COLOR_WARN;

    if (s_rf.cc1101_present || s_rf.nrf24_present) {
        radio_color = COLOR_ACCENT;
    }

    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    lcd_fill_rect(0, 0, LCD_H_RES, 22, COLOR_BAR);
    lcd_draw_text(8, 7, "Stick RF 2in1", COLOR_FG, COLOR_BAR, 1);

    lcd_draw_text(8, 32, "SCHEDA", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 44, board_name(), COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 64, "RADIO ATTIVA", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 76, s_rf.active_radio, radio_color, COLOR_BG, 1);

    lcd_draw_text(8, 96, "CC1101", COLOR_MUTED, COLOR_BG, 1);
    if (s_rf.cc1101_present) {
        snprintf(line, sizeof(line), "ok v%02X", s_rf.cc1101_version);
        lcd_draw_text(8, 108, line, COLOR_ACCENT, COLOR_BG, 1);
    } else {
        lcd_draw_text(8, 108, "assente", COLOR_WARN, COLOR_BG, 1);
    }

    lcd_draw_text(8, 128, "NRF24", COLOR_MUTED, COLOR_BG, 1);
    if (s_rf.nrf24_present) {
        snprintf(line, sizeof(line), "ok aw%u", s_rf.nrf24_setup_aw);
        lcd_draw_text(8, 140, line, COLOR_ACCENT, COLOR_BG, 1);
    } else {
        lcd_draw_text(8, 140, "assente", COLOR_WARN, COLOR_BG, 1);
    }

    lcd_draw_text(8, 164, "SPI G0/32/33", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 176, "CS26 CE25", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 196, "Switch sul modulo", COLOR_FG, COLOR_BG, 1);
    lcd_draw_text(8, 216, "BtnA/B riesegui", COLOR_MUTED, COLOR_BG, 1);
}

static void refresh_scan(void)
{
    rf_detect_scan(&s_rf);
    lcd_show_status();
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(board_init());
    lcd_init();
    lcd_draw_text(8, 110, "Avvio RF...", COLOR_FG, COLOR_BG, 1);

    ESP_ERROR_CHECK(rf_detect_init());

    gpio_config_t btn_cfg = {
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << BTN_A) | (1ULL << BTN_B),
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn_cfg));

    refresh_scan();
    ESP_LOGI(TAG, "rilevamento Stick RF 2in1 avviato su %s", board_name());

    int last_a = 1;
    int last_b = 1;
    int ticks = 0;
    while (1) {
        int a = gpio_get_level(BTN_A);
        int b = gpio_get_level(BTN_B);
        bool pressed = (last_a == 1 && a == 0) || (last_b == 1 && b == 0);
        last_a = a;
        last_b = b;
        ticks++;
        if (pressed || ticks >= 20) {
            refresh_scan();
            ticks = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
