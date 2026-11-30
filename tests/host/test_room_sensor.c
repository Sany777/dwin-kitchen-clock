#include "espnow_devices.h"
#include "freshness_utils.h"
#include "freertos/FreeRTOS.h"

#include <assert.h>
#include <string.h>

static esp_now_recv_cb_t receive_packet;
static int64_t now_us = INT64_C(1000000);
static bool locked;

esp_err_t esp_now_init(void)
{
    return ESP_OK;
}

esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t callback)
{
    assert(receive_packet == NULL);
    receive_packet = callback;
    return ESP_OK;
}

int64_t esp_timer_get_time(void)
{
    return now_us;
}

void taskENTER_CRITICAL(portMUX_TYPE *lock)
{
    assert(lock != NULL && !locked);
    locked = true;
}

void taskEXIT_CRITICAL(portMUX_TYPE *lock)
{
    assert(lock != NULL && locked);
    locked = false;
}

int main(void)
{
    room_sensor_sample_t sample = {0};
    assert(!espnow_room_sensor_snapshot(&sample));
    assert(!espnow_room_sensor_snapshot(NULL));
    espnow_devices_init();
    espnow_devices_init();

    uint8_t source[] = {0xAA, 1U, 2U, 3U, 4U, 5U};
    uint8_t other[] = {0xBB, 1U, 2U, 3U, 4U, 5U};
    wifi_pkt_rx_ctrl_t rx = {.rssi = -36};
    esp_now_recv_info_t info = {.src_addr = source, .rx_ctrl = &rx};
    uint8_t message[] = {0x4BU, 0x43U, 1U, 0x2EU, 0xFBU, 0xD2U, 0x11U};

    receive_packet(&info, message, 6);
    assert(!espnow_room_sensor_snapshot(&sample));
    espnow_device_info_t device;
    assert(espnow_devices_snapshot(&device, 1U) == 1U && device.rssi == -36);

    receive_packet(&info, message, (int)sizeof(message));
    assert(espnow_room_sensor_snapshot(&sample));
    assert(memcmp(sample.mac, source, sizeof(source)) == 0);
    assert(sample.temperature_centi_c == -1234 && sample.humidity_centi_percent == 4562U);
    const int64_t first_reading = sample.updated_at_us;

    now_us += ROOM_SENSOR_MAX_AGE_US;
    assert(timestamp_is_fresh(first_reading, now_us, ROOM_SENSOR_MAX_AGE_US));
    now_us++;
    info.src_addr = other;
    receive_packet(&info, message, (int)sizeof(message));
    info.src_addr = source;
    message[2] = 2U;
    receive_packet(&info, message, (int)sizeof(message));
    message[2] = 1U;
    message[6] = 0xFFU;
    receive_packet(&info, message, (int)sizeof(message));
    assert(espnow_room_sensor_snapshot(&sample) && sample.updated_at_us == first_reading);
    assert(!timestamp_is_fresh(sample.updated_at_us, now_us, ROOM_SENSOR_MAX_AGE_US));

    message[3] = 0xC4U;
    message[4] = 0x09U;
    message[5] = 0x10U;
    message[6] = 0x27U;
    receive_packet(&info, message, (int)sizeof(message));
    assert(espnow_room_sensor_snapshot(&sample) && sample.updated_at_us == now_us);
    assert(sample.temperature_centi_c == 2500 && sample.humidity_centi_percent == 10000U);
    return 0;
}
