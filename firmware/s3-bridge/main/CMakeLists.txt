idf_component_register(SRCS "main.c" "improv.c" "display.c" "ota.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_driver_uart esp_driver_gpio esp_driver_spi esp_lcd esp_wifi esp_netif esp_event
                                nvs_flash lwip esp_timer esp_http_server app_update espressif__esp-serial-flasher)
