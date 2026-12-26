#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "board";

#define I2C_PORT        I2C_NUM_0
#define I2C_PIN_SDA     21
#define I2C_PIN_SCL     22
#define AXP192_ADDR     0x34
#define PLUS2_HOLD_PIN  4
#define PLUS2_BL_PIN    27

static board_model_t s_model = BOARD_STICKC_PLUS2;
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_axp;

static esp_err_t axp_write(uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(s_axp, buf, sizeof(buf), 100);
}

static esp_err_t axp_read(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(s_axp, &reg, 1, value, 1, 100);
}

static esp_err_t axp192_init(void)
{
    uint8_t power = 0;

    ESP_ERROR_CHECK(axp_write(0x28, 0xCC));
    ESP_ERROR_CHECK(axp_write(0x82, 0xFF));
    ESP_ERROR_CHECK(axp_write(0x33, 0xC0));
    ESP_ERROR_CHECK(axp_read(0x12, &power));
    ESP_ERROR_CHECK(axp_write(0x12, (uint8_t)(power | 0x4D)));
    ESP_ERROR_CHECK(axp_write(0x36, 0x0C));
    ESP_ERROR_CHECK(axp_write(0x91, 0xF0));
    ESP_ERROR_CHECK(axp_write(0x90, 0x02));
    ESP_ERROR_CHECK(axp_write(0x30, 0x80));
    ESP_ERROR_CHECK(axp_write(0x39, 0xFC));
    ESP_ERROR_CHECK(axp_write(0x35, 0xA2));
    ESP_ERROR_CHECK(axp_write(0x32, 0x46));
    ESP_LOGI(TAG, "AXP192 pronto, LCD alimentato");
    return ESP_OK;
}

esp_err_t board_init(void)
{
    gpio_config_t hold_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = 1ULL << PLUS2_HOLD_PIN,
    };
    ESP_ERROR_CHECK(gpio_config(&hold_cfg));
    gpio_set_level(PLUS2_HOLD_PIN, 1);

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_PORT,
        .sda_io_num = I2C_PIN_SDA,
        .scl_io_num = I2C_PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));

    if (i2c_master_probe(s_i2c_bus, AXP192_ADDR, 100) == ESP_OK) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = AXP192_ADDR,
            .scl_speed_hz = 400000,
        };
        ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_axp));
        s_model = BOARD_STICKC_PLUS;
        ESP_ERROR_CHECK(axp192_init());
    } else {
        s_model = BOARD_STICKC_PLUS2;
        gpio_config_t bl_cfg = {
            .mode = GPIO_MODE_OUTPUT,
            .pin_bit_mask = 1ULL << PLUS2_BL_PIN,
        };
        ESP_ERROR_CHECK(gpio_config(&bl_cfg));
        gpio_set_level(PLUS2_BL_PIN, 0);
        ESP_LOGI(TAG, "AXP192 assente, profilo StickC Plus2");
    }

    ESP_LOGI(TAG, "scheda %s", board_name());
    return ESP_OK;
}

board_model_t board_model(void)
{
    return s_model;
}

const char *board_name(void)
{
    return s_model == BOARD_STICKC_PLUS ? "StickC Plus" : "StickC Plus2";
}

int board_lcd_dc_pin(void)
{
    return s_model == BOARD_STICKC_PLUS ? 23 : 14;
}

int board_lcd_rst_pin(void)
{
    return s_model == BOARD_STICKC_PLUS ? 18 : 12;
}

void board_backlight(bool on)
{
    if (s_model == BOARD_STICKC_PLUS) {
        uint8_t reg = 0;
        if (s_axp == NULL || axp_read(0x28, &reg) != ESP_OK) {
            return;
        }
        uint8_t level = on ? 0xC0 : 0x00;
        axp_write(0x28, (uint8_t)((reg & 0x0F) | level));
        return;
    }
    gpio_set_level(PLUS2_BL_PIN, on ? 1 : 0);
}
