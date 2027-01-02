/*
 * Firmware modem portatile per M5StickS3 (ESP32-S3-PICO-1-N8R8).
 *
 * Hotspot Wi-Fi con NAT verso un uplink 2,4 GHz oppure un modem
 * cellulare PPPoS sulla porta Grove. Configurazione da pagina web.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nvs_flash.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"

#include "ble_app.h"
#include "board.h"
#include "config_store.h"
#include "dns_fwd.h"
#include "firewall.h"
#include "font5x7.h"
#include "ip_net.h"
#include "modem_app.h"
#include "uplink.h"
#include "web_ui.h"

static const char *TAG = "m5sticks3-modem";

#define LCD_HOST           SPI3_HOST
#define LCD_H_RES          135
#define LCD_V_RES          240
#define LCD_PIN_MOSI       39
#define LCD_PIN_SCLK       40
#define LCD_PIN_DC         45
#define LCD_PIN_CS         41
#define LCD_PIN_RST        21
#define LCD_PIN_BL         38
#define LCD_PIXEL_CLOCK_HZ (40 * 1000 * 1000)

#define I2C_PORT           I2C_NUM_1
#define I2C_PIN_SDA        47
#define I2C_PIN_SCL        48
#define M5PM1_ADDR         0x6E

#define BTN_KEY1           11
#define BTN_KEY2           12

#define COLOR_BG           0x0000
#define COLOR_FG           0xFFFF
#define COLOR_ACCENT       0x07E0
#define COLOR_MUTED        0x8410
#define COLOR_BAR          0x001F
#define COLOR_WARN         0xFD20

static esp_lcd_panel_handle_t s_panel;
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_pm1;
static app_config_t s_cfg;
static int s_bat_mv;
static bool s_pm1_ok;

static uint16_t rgb565_be(uint16_t color)
{
    return (uint16_t)((color << 8) | (color >> 8));
}

static esp_err_t pm1_read(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(s_pm1, &reg, 1, value, 1, 100);
}

static esp_err_t pm1_write(uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(s_pm1, buf, sizeof(buf), 100);
}

static esp_err_t pm1_bit_on(uint8_t reg, uint8_t mask)
{
    uint8_t value = 0;
    ESP_RETURN_ON_ERROR(pm1_read(reg, &value), TAG, "pm1 read");
    return pm1_write(reg, (uint8_t)(value | mask));
}

static esp_err_t pm1_bit_off(uint8_t reg, uint8_t mask)
{
    uint8_t value = 0;
    ESP_RETURN_ON_ERROR(pm1_read(reg, &value), TAG, "pm1 read");
    return pm1_write(reg, (uint8_t)(value & (uint8_t)~mask));
}

static uint16_t pm1_read_u16(uint8_t reg_l)
{
    uint8_t lo = 0;
    uint8_t hi = 0;
    if (pm1_read(reg_l, &lo) != ESP_OK || pm1_read((uint8_t)(reg_l + 1), &hi) != ESP_OK) {
        return 0;
    }
    return (uint16_t)(lo | ((uint16_t)hi << 8));
}

static void pm1_enable_lcd_power(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_PORT,
        .sda_io_num = I2C_PIN_SDA,
        .scl_io_num = I2C_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = M5PM1_ADDR,
        .scl_speed_hz = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_pm1));

    uint8_t id = 0;
    if (pm1_read(0x00, &id) != ESP_OK) {
        ESP_LOGW(TAG, "M5PM1 non risponde, il display puo restare spento");
        return;
    }
    s_pm1_ok = true;
    ESP_LOGI(TAG, "M5PM1 id=0x%02x", id);

    /* PM1 GPIO2 alto = L3B acceso = alimentazione LCD. */
    ESP_ERROR_CHECK(pm1_bit_off(0x16, 1 << 2));
    ESP_ERROR_CHECK(pm1_bit_on(0x10, 1 << 2));
    ESP_ERROR_CHECK(pm1_bit_off(0x13, 1 << 2));
    ESP_ERROR_CHECK(pm1_bit_on(0x11, 1 << 2));
    ESP_ERROR_CHECK(pm1_write(0x09, 0x00));

    /* 5V Grove in uscita, solo se non c'e gia alimentazione esterna sul pin. */
    uint16_t vout = pm1_read_u16(0x26);
    if (vout < 4000) {
        pm1_bit_on(0x06, 1 << 3);
        ESP_LOGI(TAG, "Grove 5V in uscita per modem esterno");
    } else {
        ESP_LOGW(TAG, "5VOUT gia presente (%u mV), boost non attivato", vout);
    }
    vTaskDelay(pdMS_TO_TICKS(100));
}

int board_battery_mv(void)
{
    if (!s_pm1_ok) {
        return 0;
    }
    uint16_t mv = pm1_read_u16(0x22);
    if (mv >= 2500 && mv <= 4500) {
        s_bat_mv = mv;
    }
    return s_bat_mv;
}

int board_battery_percent(void)
{
    int mv = board_battery_mv();
    if (mv <= 0) {
        return -1;
    }
    if (mv >= 4200) {
        return 100;
    }
    if (mv <= 3300) {
        return 0;
    }
    return (mv - 3300) * 100 / 900;
}

static void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return;
    }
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
    gpio_config_t bl_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << LCD_PIN_BL,
    };
    ESP_ERROR_CHECK(gpio_config(&bl_cfg));
    gpio_set_level(LCD_PIN_BL, 0);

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
        .dc_gpio_num = LCD_PIN_DC,
        .cs_gpio_num = LCD_PIN_CS,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 10,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io_handle));

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = LCD_PIN_RST,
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
    gpio_set_level(LCD_PIN_BL, 1);
}

static void clip_text(char *dst, size_t dst_len, const char *src)
{
    strncpy(dst, src, dst_len - 1);
    dst[dst_len - 1] = '\0';
}

static void lcd_show_status(void)
{
    char line[32];
    char clipped[23];

    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    lcd_fill_rect(0, 0, LCD_H_RES, 22, COLOR_BAR);
    lcd_draw_text(8, 7, "Modem StickS3", COLOR_FG, COLOR_BAR, 1);

    lcd_draw_text(8, 28, "HOTSPOT", COLOR_MUTED, COLOR_BG, 1);
    clip_text(clipped, sizeof(clipped), s_cfg.ap_ssid);
    lcd_draw_text(8, 40, clipped, COLOR_ACCENT, COLOR_BG, 1);

    snprintf(line, sizeof(line), "IP %s", s_cfg.ap_ip);
    lcd_draw_text(8, 56, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "CLIENTI %d/%d", uplink_client_count(), UPLINK_AP_MAX_STA);
    lcd_draw_text(8, 70, line, COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 88, "UPLINK", COLOR_MUTED, COLOR_BG, 1);
    clip_text(clipped, sizeof(clipped), uplink_status_it());
    lcd_draw_text(8, 100, clipped, uplink_online() ? COLOR_ACCENT : COLOR_WARN, COLOR_BG, 1);

    if (uplink_wifi_online()) {
        clip_text(clipped, sizeof(clipped), uplink_wifi_ssid());
        lcd_draw_text(8, 114, clipped, COLOR_FG, COLOR_BG, 1);
        snprintf(line, sizeof(line), "SEG %d dBm", uplink_wifi_rssi());
        lcd_draw_text(8, 128, line, COLOR_FG, COLOR_BG, 1);
    } else if (modem_app_online() && modem_app_rssi_dbm() != 0) {
        snprintf(line, sizeof(line), "SEG %d dBm", modem_app_rssi_dbm());
        lcd_draw_text(8, 114, line, COLOR_FG, COLOR_BG, 1);
        lcd_draw_text(8, 128, "via modem PPP", COLOR_FG, COLOR_BG, 1);
    } else {
        lcd_draw_text(8, 114, "Configura da web", COLOR_MUTED, COLOR_BG, 1);
        lcd_draw_text(8, 128, "o attendi modem", COLOR_MUTED, COLOR_BG, 1);
    }

    int pct = board_battery_percent();
    int mv = board_battery_mv();
    if (pct >= 0) {
        snprintf(line, sizeof(line), "BAT %d%% %d.%02dV", pct, mv / 1000, (mv % 1000) / 10);
    } else {
        snprintf(line, sizeof(line), "BAT n.d.");
    }
    lcd_draw_text(8, 148, line, COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 166, "BLE", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(40, 166, ble_app_status(), COLOR_FG, COLOR_BG, 1);
    lcd_draw_text(8, 180, "MODEM", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(52, 180, modem_app_status(), COLOR_FG, COLOR_BG, 1);

    snprintf(line, sizeof(line), "http://%s", s_cfg.ap_ip);
    lcd_draw_text(8, 200, line, COLOR_ACCENT, COLOR_BG, 1);
    lcd_draw_text(8, 220, "KEY1 pagina KEY2 agg", COLOR_MUTED, COLOR_BG, 1);
}

static int s_page;

static void lcd_show_ip(void)
{
    char ip[16], gw[16], dns[16], line[32];
    ip_net_uplink_info(ip, gw, dns, sizeof(ip));
    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    lcd_fill_rect(0, 0, LCD_H_RES, 22, COLOR_BAR);
    lcd_draw_text(8, 7, "Indirizzi", COLOR_FG, COLOR_BAR, 1);
    snprintf(line, sizeof(line), "AP %s", s_cfg.ap_ip);
    lcd_draw_text(8, 36, line, COLOR_ACCENT, COLOR_BG, 1);
    snprintf(line, sizeof(line), "MASK %s", s_cfg.ap_mask);
    lcd_draw_text(8, 52, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "DHCP %s", s_cfg.dhcp_start);
    lcd_draw_text(8, 72, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "  %s", s_cfg.dhcp_end);
    lcd_draw_text(8, 88, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "UP %s", ip);
    lcd_draw_text(8, 112, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "GW %s", gw);
    lcd_draw_text(8, 128, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "DNS %s", dns);
    lcd_draw_text(8, 144, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "PUB %s", ip_net_public_ip());
    lcd_draw_text(8, 160, line, COLOR_FG, COLOR_BG, 1);
    lcd_draw_text(8, 220, "KEY1 pagina", COLOR_MUTED, COLOR_BG, 1);
}

static void lcd_show_ble(void)
{
    char line[32];
    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    lcd_fill_rect(0, 0, LCD_H_RES, 22, COLOR_BAR);
    lcd_draw_text(8, 7, "Bluetooth", COLOR_FG, COLOR_BAR, 1);
    lcd_draw_text(8, 40, s_cfg.ble_name, COLOR_ACCENT, COLOR_BG, 1);
    lcd_draw_text(8, 60, ble_app_status(), COLOR_FG, COLOR_BG, 1);
    lcd_draw_text(8, 84, s_cfg.ble_enabled ? "BLE acceso" : "BLE spento", COLOR_FG, COLOR_BG, 1);
    lcd_draw_text(8, 104, s_cfg.ble_pin_on ? "PIN richiesto" : "PIN spento", COLOR_FG, COLOR_BG, 1);
    if (ble_app_passkey()[0]) {
        snprintf(line, sizeof(line), "PIN %s", ble_app_passkey());
        lcd_draw_text(8, 128, line, COLOR_WARN, COLOR_BG, 1);
    }
    lcd_draw_text(8, 160, "KEY2 accende/spegne", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 180, "Poi riavvia", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 220, "KEY1 pagina", COLOR_MUTED, COLOR_BG, 1);
}

static void lcd_show_firewall(void)
{
    firewall_cfg_t *fw = firewall_cfg();
    char line[32];
    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    lcd_fill_rect(0, 0, LCD_H_RES, 22, COLOR_BAR);
    lcd_draw_text(8, 7, "Firewall", COLOR_FG, COLOR_BAR, 1);
    lcd_draw_text(8, 36, fw->enabled ? "acceso" : "spento", COLOR_ACCENT, COLOR_BG, 1);
    snprintf(line, sizeof(line), "Profilo %s", firewall_preset_it(fw->preset));
    lcd_draw_text(8, 56, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "Ingresso %lu", (unsigned long)fw->drop_inbound);
    lcd_draw_text(8, 76, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "Regole %lu", (unsigned long)fw->drop_rule);
    lcd_draw_text(8, 96, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "Client %lu", (unsigned long)fw->drop_client);
    lcd_draw_text(8, 116, line, COLOR_FG, COLOR_BG, 1);
    snprintf(line, sizeof(line), "DNS %lu", (unsigned long)fw->drop_dns);
    lcd_draw_text(8, 136, line, COLOR_FG, COLOR_BG, 1);
    if (firewall_alert()[0]) {
        lcd_draw_text(8, 160, "Nuovo dispositivo", COLOR_WARN, COLOR_BG, 1);
        lcd_draw_text(8, 176, firewall_alert(), COLOR_WARN, COLOR_BG, 1);
        lcd_draw_text(8, 196, "KEY2 chiude avviso", COLOR_MUTED, COLOR_BG, 1);
    }
    lcd_draw_text(8, 220, "KEY1 pagina", COLOR_MUTED, COLOR_BG, 1);
}

static void lcd_show_page(void)
{
    if (s_page == 1) {
        lcd_show_ip();
    } else if (s_page == 2) {
        lcd_show_ble();
    } else if (s_page == 3) {
        lcd_show_firewall();
    } else {
        lcd_show_status();
    }
}

static void ui_task(void *arg)
{
    (void)arg;
    gpio_config_t btn_cfg = {
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << BTN_KEY1) | (1ULL << BTN_KEY2),
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn_cfg));

    char last[192] = {0};
    while (1) {
        char now[192];
        bool key1 = gpio_get_level(BTN_KEY1) == 0;
        bool key2 = gpio_get_level(BTN_KEY2) == 0;
        static bool key1_was;
        static bool key2_was;
        if (key1 && !key1_was) {
            s_page = (s_page + 1) % 4;
        }
        if (key2 && !key2_was && s_page == 2) {
            s_cfg.ble_enabled = !s_cfg.ble_enabled;
            config_store_save(&s_cfg);
            esp_restart();
        }
        if (key2 && !key2_was && s_page == 3) {
            firewall_clear_alert();
        }
        key1_was = key1;
        key2_was = key2;
        snprintf(now, sizeof(now), "%d|%s|%s|%s|%d|%d|%s|%s|%d|%s",
                 uplink_client_count(), uplink_status_it(), ble_app_status(), modem_app_status(),
                 uplink_wifi_rssi(), board_battery_percent(),
                 uplink_online() ? "on" : "off", s_cfg.ap_ip, s_page, firewall_alert());
        if (key1 || key2 || strcmp(last, now) != 0) {
            lcd_show_page();
            strncpy(last, now, sizeof(last) - 1);
        }
        vTaskDelay(pdMS_TO_TICKS((key1 || key2) ? 250 : 500));
    }
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_ERROR_CHECK(config_store_load(&s_cfg));

    pm1_enable_lcd_power();
    lcd_init();
    lcd_draw_text(8, 110, "Avvio modem...", COLOR_FG, COLOR_BG, 1);

    ESP_ERROR_CHECK(firewall_start(s_cfg.mod_firewall));
    ESP_ERROR_CHECK(uplink_start(&s_cfg));
    ESP_ERROR_CHECK(dns_fwd_start());
    ip_net_public_start();
    ble_app_set_config(&s_cfg);
    ble_app_start();
    modem_app_start(&s_cfg);
    ESP_ERROR_CHECK(web_ui_start(&s_cfg));
    xTaskCreate(ui_task, "ui", 4096, NULL, 4, NULL);

    lcd_show_page();
}
