#include "rf_detect.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rf-detect";

/* Stick RF 2in1 on StickC Plus / Plus2: header + Grove SPI. */
#define RF_PIN_SCK   0
#define RF_PIN_MISO  33
#define RF_PIN_MOSI  32
#define RF_PIN_CS    26
#define RF_PIN_CE    25
#define RF_PIN_G36   36

#define RF_SPI_HOST  SPI3_HOST
#define RF_SPI_HZ    (4 * 1000 * 1000)

static spi_device_handle_t s_spi;

static void cs_level(int level)
{
    gpio_set_level(RF_PIN_CS, level);
}

static esp_err_t spi_xfer(const uint8_t *tx, uint8_t *rx, size_t len)
{
    spi_transaction_t txn = {
        .length = len * 8,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    return spi_device_polling_transmit(s_spi, &txn);
}

static bool cc1101_wait_ready(void)
{
    for (int i = 0; i < 100; i++) {
        if (gpio_get_level(RF_PIN_MISO) == 0) {
            return true;
        }
        esp_rom_delay_us(100);
    }
    return false;
}

static bool cc1101_read_status(uint8_t addr, uint8_t *value)
{
    uint8_t tx[2] = {(uint8_t)(addr | 0xC0), 0x00};
    uint8_t rx[2] = {0};

    cs_level(0);
    if (!cc1101_wait_ready()) {
        cs_level(1);
        return false;
    }
    esp_err_t err = spi_xfer(tx, rx, sizeof(tx));
    cs_level(1);
    if (err != ESP_OK) {
        return false;
    }
    *value = rx[1];
    return true;
}

static bool nrf24_read_reg(uint8_t reg, uint8_t *value)
{
    uint8_t tx[2] = {(uint8_t)(reg & 0x1F), 0xFF};
    uint8_t rx[2] = {0};

    cs_level(0);
    esp_err_t err = spi_xfer(tx, rx, sizeof(tx));
    cs_level(1);
    if (err != ESP_OK) {
        return false;
    }
    *value = rx[1];
    return true;
}

static bool nrf24_write_reg(uint8_t reg, uint8_t value)
{
    uint8_t tx[2] = {(uint8_t)(0x20 | (reg & 0x1F)), value};
    uint8_t rx[2] = {0};

    cs_level(0);
    esp_err_t err = spi_xfer(tx, rx, sizeof(tx));
    cs_level(1);
    return err == ESP_OK;
}

static bool probe_cc1101(rf_detect_result_t *out)
{
    uint8_t partnum = 0xFF;
    uint8_t version = 0xFF;

    if (!cc1101_read_status(0x30, &partnum) || !cc1101_read_status(0x31, &version)) {
        return false;
    }

    out->cc1101_partnum = partnum;
    out->cc1101_version = version;
    /* CC1101 PARTNUM is 0x00. VERSION 0x00/0xFF means the bus is floating. */
    return partnum == 0x00 && version != 0x00 && version != 0xFF;
}

static bool probe_nrf24(rf_detect_result_t *out)
{
    uint8_t config = 0xFF;
    uint8_t setup_aw = 0xFF;
    uint8_t written = 0;
    uint8_t readback = 0xFF;

    if (!nrf24_read_reg(0x00, &config) || !nrf24_read_reg(0x03, &setup_aw)) {
        return false;
    }
    if (config == 0x00 || config == 0xFF || setup_aw < 1 || setup_aw > 3) {
        return false;
    }

    written = (uint8_t)(config ^ 0x08);
    if (!nrf24_write_reg(0x00, written) || !nrf24_read_reg(0x00, &readback)) {
        nrf24_write_reg(0x00, config);
        return false;
    }
    nrf24_write_reg(0x00, config);

    out->nrf24_config = config;
    out->nrf24_setup_aw = setup_aw;
    return readback == written;
}

esp_err_t rf_detect_init(void)
{
    gpio_config_t out_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << RF_PIN_CS) | (1ULL << RF_PIN_CE),
    };
    ESP_ERROR_CHECK(gpio_config(&out_cfg));
    gpio_set_level(RF_PIN_CS, 1);
    gpio_set_level(RF_PIN_CE, 0);

    gpio_config_t g36_cfg = {
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = 1ULL << RF_PIN_G36,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&g36_cfg));

    spi_bus_config_t bus_cfg = {
        .sclk_io_num = RF_PIN_SCK,
        .mosi_io_num = RF_PIN_MOSI,
        .miso_io_num = RF_PIN_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 32,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(RF_SPI_HOST, &bus_cfg, SPI_DMA_DISABLED));

    spi_device_interface_config_t dev_cfg = {
        .mode = 0,
        .clock_speed_hz = RF_SPI_HZ,
        .spics_io_num = -1,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(RF_SPI_HOST, &dev_cfg, &s_spi));
    ESP_LOGI(TAG, "SPI RF SCK=%d MOSI=%d MISO=%d CS=%d CE=%d",
             RF_PIN_SCK, RF_PIN_MOSI, RF_PIN_MISO, RF_PIN_CS, RF_PIN_CE);
    return ESP_OK;
}

esp_err_t rf_detect_scan(rf_detect_result_t *out)
{
    memset(out, 0, sizeof(*out));
    gpio_set_level(RF_PIN_CE, 0);
    cs_level(1);
    vTaskDelay(pdMS_TO_TICKS(5));

    out->cc1101_present = probe_cc1101(out);
    out->nrf24_present = probe_nrf24(out);

    if (out->cc1101_present && !out->nrf24_present) {
        out->active_radio = "CC1101";
    } else if (out->nrf24_present && !out->cc1101_present) {
        out->active_radio = "NRF24";
    } else if (out->cc1101_present && out->nrf24_present) {
        out->active_radio = "entrambe";
    } else {
        out->active_radio = "nessuna";
    }

    ESP_LOGI(TAG, "scan %s cc1101=%d part=0x%02x ver=0x%02x nrf24=%d cfg=0x%02x aw=0x%02x",
             out->active_radio,
             out->cc1101_present, out->cc1101_partnum, out->cc1101_version,
             out->nrf24_present, out->nrf24_config, out->nrf24_setup_aw);
    return ESP_OK;
}
