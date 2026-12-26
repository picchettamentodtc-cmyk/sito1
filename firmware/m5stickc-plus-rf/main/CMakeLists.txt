idf_component_register(
    SRCS "main.c" "board.c" "rf_detect.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        nvs_flash
        esp_lcd
        driver
        esp_driver_gpio
        esp_driver_spi
        esp_driver_i2c
)
