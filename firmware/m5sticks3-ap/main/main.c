/*
 * Firmware Access Point per M5StickS3 (ESP32-S3-PICO-1-N8R8).
 *
 * All'avvio crea la rete Wi-Fi M5StickS3-AP, avvia il GATT BLE NimBLE
 * e il modem cellulare PPPoS su Grove, poi mostra lo stato sul display.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/param.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

#include "ble_app.h"
#include "font5x7.h"
#include "modem_app.h"

static const char *TAG = "m5sticks3-ap";

#define AP_SSID            "M5StickS3-AP"
#define AP_PASS            "m5sticks3"
#define AP_CHANNEL         1
#define AP_MAX_STA         4
#define AP_IP              "192.168.4.1"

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

static esp_lcd_panel_handle_t s_panel;
static volatile int s_sta_count;
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_pm1;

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
    ESP_LOGI(TAG, "M5PM1 id=0x%02x", id);

    /* PM1 GPIO2 alto = L3B acceso = alimentazione LCD. */
    ESP_ERROR_CHECK(pm1_bit_off(0x16, 1 << 2));
    ESP_ERROR_CHECK(pm1_bit_on(0x10, 1 << 2));
    ESP_ERROR_CHECK(pm1_bit_off(0x13, 1 << 2));
    ESP_ERROR_CHECK(pm1_bit_on(0x11, 1 << 2));
    ESP_ERROR_CHECK(pm1_write(0x09, 0x00));
    vTaskDelay(pdMS_TO_TICKS(100));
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

static void lcd_show_status(void)
{
    char line[24];

    lcd_fill_rect(0, 0, LCD_H_RES, LCD_V_RES, COLOR_BG);
    lcd_fill_rect(0, 0, LCD_H_RES, 22, COLOR_BAR);
    lcd_draw_text(8, 7, "M5StickS3 AP", COLOR_FG, COLOR_BAR, 1);

    lcd_draw_text(8, 32, "SSID", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 44, AP_SSID, COLOR_ACCENT, COLOR_BG, 1);

    lcd_draw_text(8, 64, "PASSWORD", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 76, AP_PASS, COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 96, "IP", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(8, 108, AP_IP, COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 128, "CLIENTI", COLOR_MUTED, COLOR_BG, 1);
    snprintf(line, sizeof(line), "%d / %d", s_sta_count, AP_MAX_STA);
    lcd_draw_text(8, 140, line, COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 164, "BLE", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(40, 164, ble_app_status(), COLOR_FG, COLOR_BG, 1);
    lcd_draw_text(8, 178, "MODEM", COLOR_MUTED, COLOR_BG, 1);
    lcd_draw_text(52, 178, modem_app_status(), COLOR_FG, COLOR_BG, 1);

    lcd_draw_text(8, 198, "http://192.168.4.1", COLOR_ACCENT, COLOR_BG, 1);
    lcd_draw_text(8, 220, "KEY1/KEY2 aggiorna", COLOR_MUTED, COLOR_BG, 1);
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "join " MACSTR " aid=%d", MAC2STR(event->mac), event->aid);
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)event_data;
        ESP_LOGI(TAG, "leave " MACSTR " aid=%d", MAC2STR(event->mac), event->aid);
    }

    wifi_sta_list_t sta_list;
    if (esp_wifi_ap_get_sta_list(&sta_list) == ESP_OK) {
        s_sta_count = sta_list.num;
    }
}

static void wifi_init_softap(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = AP_SSID,
            .ssid_len = strlen(AP_SSID),
            .channel = AP_CHANNEL,
            .password = AP_PASS,
            .max_connection = AP_MAX_STA,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .required = false,
            },
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "AP pronto SSID:%s password:%s ip:%s", AP_SSID, AP_PASS, AP_IP);
}

static const char PAGE_HTML[] =
    "<!DOCTYPE html><html lang='it'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>M5StickS3 AP</title>"
    "<style>body{font-family:sans-serif;background:#111;color:#eee;margin:24px}"
    "h1{color:#6f6} code{background:#222;padding:2px 6px}</style></head><body>"
    "<h1>M5StickS3 Access Point</h1>"
    "<p>Rete attiva sul dispositivo.</p>"
    "<p>SSID: <code>" AP_SSID "</code></p>"
    "<p>Password: <code>" AP_PASS "</code></p>"
    "<p>IP: <code>" AP_IP "</code></p>"
    "<p>BLE: NimBLE GATT, nome <code>M5StickS3</code></p>"
    "<p>Modem: esp_modem PPPoS su Grove G9/G10</p>"
    "<p><a href='/status' style='color:#6cf'>Stato JSON</a></p>"
    "</body></html>";

static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, PAGE_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    char json[256];
    snprintf(json, sizeof(json),
             "{\"device\":\"M5StickS3\",\"mode\":\"ap\",\"ssid\":\"%s\",\"ip\":\"%s\",\"clients\":%d,\"ble\":\"%s\",\"modem\":\"%s\"}",
             AP_SSID, AP_IP, s_sta_count, ble_app_status(), modem_app_status());
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t captive_get_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static httpd_handle_t start_webserver(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.max_uri_handlers = 12;
    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        return NULL;
    }

    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = root_get_handler},
        {.uri = "/status", .method = HTTP_GET, .handler = status_get_handler},
        {.uri = "/generate_204", .method = HTTP_GET, .handler = captive_get_handler},
        {.uri = "/hotspot-detect.html", .method = HTTP_GET, .handler = captive_get_handler},
        {.uri = "/connecttest.txt", .method = HTTP_GET, .handler = captive_get_handler},
        {.uri = "/ncsi.txt", .method = HTTP_GET, .handler = captive_get_handler},
        {.uri = "/*", .method = HTTP_GET, .handler = captive_get_handler},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(server, &routes[i]);
    }
    return server;
}

static void dns_server_task(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket DNS fallito");
        vTaskDelete(NULL);
        return;
    }

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind DNS fallito");
        close(sock);
        vTaskDelete(NULL);
        return;
    }

    uint8_t rx[512];
    uint8_t tx[512];
    while (1) {
        struct sockaddr_in source;
        socklen_t slen = sizeof(source);
        int len = recvfrom(sock, rx, sizeof(rx), 0, (struct sockaddr *)&source, &slen);
        if (len < 12) {
            continue;
        }

        memcpy(tx, rx, (size_t)len);
        tx[2] = 0x81;
        tx[3] = 0x80;
        tx[6] = 0x00;
        tx[7] = 0x01;
        tx[8] = 0x00;
        tx[9] = 0x00;
        tx[10] = 0x00;
        tx[11] = 0x00;

        int out = len;
        if (out + 16 >= (int)sizeof(tx)) {
            continue;
        }
        tx[out++] = 0xC0;
        tx[out++] = 0x0C;
        tx[out++] = 0x00;
        tx[out++] = 0x01;
        tx[out++] = 0x00;
        tx[out++] = 0x01;
        tx[out++] = 0x00;
        tx[out++] = 0x00;
        tx[out++] = 0x00;
        tx[out++] = 0x3C;
        tx[out++] = 0x00;
        tx[out++] = 0x04;
        tx[out++] = 192;
        tx[out++] = 168;
        tx[out++] = 4;
        tx[out++] = 1;
        sendto(sock, tx, out, 0, (struct sockaddr *)&source, slen);
    }
}

static void ui_task(void *arg)
{
    gpio_config_t btn_cfg = {
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << BTN_KEY1) | (1ULL << BTN_KEY2),
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn_cfg));

    int last_count = -1;
    while (1) {
        wifi_sta_list_t sta_list;
        if (esp_wifi_ap_get_sta_list(&sta_list) == ESP_OK) {
            s_sta_count = sta_list.num;
        }
        bool pressed = gpio_get_level(BTN_KEY1) == 0 || gpio_get_level(BTN_KEY2) == 0;
        static char last_ble[24];
        static char last_modem[24];
        bool ble_changed = strcmp(last_ble, ble_app_status()) != 0;
        bool modem_changed = strcmp(last_modem, modem_app_status()) != 0;
        if (s_sta_count != last_count || pressed || ble_changed || modem_changed) {
            lcd_show_status();
            last_count = s_sta_count;
            strncpy(last_ble, ble_app_status(), sizeof(last_ble) - 1);
            strncpy(last_modem, modem_app_status(), sizeof(last_modem) - 1);
        }
        vTaskDelay(pdMS_TO_TICKS(pressed ? 250 : 500));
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

    pm1_enable_lcd_power();
    lcd_init();
    lcd_draw_text(8, 110, "Avvio AP...", COLOR_FG, COLOR_BG, 1);

    wifi_init_softap();
    start_webserver();
    ble_app_start();
    modem_app_start();
    xTaskCreate(dns_server_task, "dns", 4096, NULL, 5, NULL);
    xTaskCreate(ui_task, "ui", 4096, NULL, 4, NULL);

    lcd_show_status();
}
