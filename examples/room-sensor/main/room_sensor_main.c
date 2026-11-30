#include "driver/i2c_master.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "room_sensor_protocol.h"

#include <string.h>

static const uint8_t destination[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static uint8_t sensor_crc(const uint8_t bytes[2])
{
    uint8_t crc = 0xFFU;
    for (size_t i = 0; i < 2U; i++) {
        crc ^= bytes[i];
        for (size_t bit = 0; bit < 8U; bit++) {
            const uint8_t shifted = (uint8_t)((uint32_t)crc << 1);
            crc = (crc & 0x80U) != 0U ? (uint8_t)(shifted ^ 0x31U) : shifted;
        }
    }
    return crc;
}

static esp_err_t read_sensor(i2c_master_dev_handle_t sensor, uint8_t packet[ROOM_PACKET_SIZE])
{
    const uint8_t measure[] = {0x24U, 0x00U};
    esp_err_t result = i2c_master_transmit(sensor, measure, sizeof(measure), 100);
    if (result != ESP_OK) {
        return result;
    }
    vTaskDelay(pdMS_TO_TICKS(30));

    uint8_t response[6];
    result = i2c_master_receive(sensor, response, sizeof(response), 100);
    if (result != ESP_OK) {
        return result;
    }
    if (sensor_crc(response) != response[2] || sensor_crc(&response[3]) != response[5]) {
        return ESP_ERR_INVALID_CRC;
    }

    const uint32_t raw_temp = ((uint32_t)response[0] << 8) | response[1];
    const uint32_t raw_humidity = ((uint32_t)response[3] << 8) | response[4];
    const int32_t temp = (int32_t)((17500U * raw_temp + 32767U) / 65535U) - 4500;
    const uint32_t humidity = (10000U * raw_humidity + 32767U) / 65535U;
    if (temp < ROOM_TEMP_MIN_CENTI_C || temp > ROOM_TEMP_MAX_CENTI_C) {
        return ESP_ERR_INVALID_RESPONSE;
    }

    const uint16_t signed_bits = (uint16_t)temp;
    packet[0] = ROOM_PACKET_MAGIC_0;
    packet[1] = ROOM_PACKET_MAGIC_1;
    packet[2] = ROOM_PACKET_VERSION;
    packet[3] = (uint8_t)(signed_bits & 0xFFU);
    packet[4] = (uint8_t)(signed_bits >> 8);
    packet[5] = (uint8_t)(humidity & 0xFFU);
    packet[6] = (uint8_t)(humidity >> 8);
    return ESP_OK;
}

static void init_radio(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wifi));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_channel(CONFIG_ROOM_SENSOR_CHANNEL, WIFI_SECOND_CHAN_NONE));
    ESP_ERROR_CHECK(esp_now_init());
    esp_now_peer_info_t peer = {.ifidx = WIFI_IF_STA, .channel = CONFIG_ROOM_SENSOR_CHANNEL};
    memcpy(peer.peer_addr, destination, sizeof(destination));
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    init_radio();

    const i2c_master_bus_config_t bus_config = {
        .i2c_port = 0,
        .sda_io_num = CONFIG_ROOM_SENSOR_SDA,
        .scl_io_num = CONFIG_ROOM_SENSOR_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    const i2c_device_config_t sensor_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x44U,
        .scl_speed_hz = 100000U,
    };
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t sensor;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_config, &bus));
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &sensor_config, &sensor));

    for (;;) {
        uint8_t packet[ROOM_PACKET_SIZE];
        const esp_err_t result = read_sensor(sensor, packet);
        if (result == ESP_OK) {
            const esp_err_t sent = esp_now_send(destination, packet, sizeof(packet));
            if (sent != ESP_OK) {
                ESP_LOGW("Room", "Could not queue sample: %s", esp_err_to_name(sent));
            }
        } else {
            ESP_LOGW("Room", "Could not read SHT31: %s", esp_err_to_name(result));
        }
        vTaskDelay(pdMS_TO_TICKS(30000));
    }
}
