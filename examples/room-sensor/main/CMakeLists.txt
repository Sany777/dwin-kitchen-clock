idf_component_register(SRCS "room_sensor_main.c"
                       INCLUDE_DIRS "../../../components/wifi/includes"
                       REQUIRES esp_driver_i2c esp_wifi esp_event esp_netif nvs_flash)
