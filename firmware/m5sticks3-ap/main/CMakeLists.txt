idf_component_register(
    SRCS "main.c" "ble_app.c" "modem_app.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        nvs_flash
        esp_wifi
        esp_netif
        esp_event
        esp_http_server
        esp_lcd
        driver
        bt
        esp_driver_gpio
        esp_driver_spi
        esp_driver_i2c
        esp_driver_uart
        lwip
)
