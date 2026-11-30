#include "espnow_devices.h"
#include "room_sensor_protocol.h"

#include "dwin_config.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdbool.h>
#include <string.h>

static espnow_device_info_t devices[MAX_SLAVE_DEVICES];
static size_t device_count;
static portMUX_TYPE devices_lock = portMUX_INITIALIZER_UNLOCKED;
static bool espnow_initialized;
static room_sensor_sample_t room_sample;
static bool room_sample_available;

static bool decode_room_sample(const uint8_t *data, int length, room_sensor_sample_t *sample)
{
  if (data == NULL || length != (int)ROOM_PACKET_SIZE || data[0] != ROOM_PACKET_MAGIC_0 ||
      data[1] != ROOM_PACKET_MAGIC_1 || data[2] != ROOM_PACKET_VERSION) {
    return false;
  }

  const uint32_t encoded_temperature = (uint32_t)data[3] | ((uint32_t)data[4] << 8);
  const int32_t temperature = encoded_temperature < 0x8000U
                                  ? (int32_t)encoded_temperature
                                  : (int32_t)encoded_temperature - INT32_C(65536);
  const uint32_t humidity = (uint32_t)data[5] | ((uint32_t)data[6] << 8);
  if (temperature < ROOM_TEMP_MIN_CENTI_C || temperature > ROOM_TEMP_MAX_CENTI_C ||
      humidity > ROOM_HUMIDITY_MAX_CENTI_PERCENT) {
    return false;
  }

  sample->temperature_centi_c = (int16_t)temperature;
  sample->humidity_centi_percent = (uint16_t)humidity;
  return true;
}

static void espnow_receive_callback(const esp_now_recv_info_t *info,
                                    const uint8_t *data, int data_len) {
  if (info == NULL || info->src_addr == NULL) {
    return;
  }

  const int64_t now_us = esp_timer_get_time();
  room_sensor_sample_t sample;
  const bool has_reading = decode_room_sample(data, data_len, &sample);
  taskENTER_CRITICAL(&devices_lock);
  size_t index = 0;
  while (index < device_count &&
         memcmp(devices[index].mac, info->src_addr, ESP_NOW_ETH_ALEN) != 0) {
    index++;
  }
  if (index == device_count) {
    if (device_count < MAX_SLAVE_DEVICES) {
      device_count++;
    } else {
      index = 0;
      for (size_t i = 1; i < device_count; i++) {
        if (devices[i].last_seen_us < devices[index].last_seen_us) {
          index = i;
        }
      }
    }
    memcpy(devices[index].mac, info->src_addr, ESP_NOW_ETH_ALEN);
  }
  devices[index].rssi = info->rx_ctrl != NULL ? info->rx_ctrl->rssi : 0;
  devices[index].last_seen_us = now_us;
  if (has_reading && (!room_sample_available ||
                      memcmp(room_sample.mac, info->src_addr, ESP_NOW_ETH_ALEN) == 0)) {
    memcpy(sample.mac, info->src_addr, sizeof(sample.mac));
    sample.updated_at_us = now_us;
    room_sample = sample;
    room_sample_available = true;
  }
  taskEXIT_CRITICAL(&devices_lock);
}

void espnow_devices_init(void) {
  if (espnow_initialized) {
    return;
  }

  const esp_err_t init_result = esp_now_init();
  if (init_result != ESP_OK && init_result != ESP_ERR_ESPNOW_EXIST) {
    return;
  }
  if (esp_now_register_recv_cb(espnow_receive_callback) == ESP_OK) {
    espnow_initialized = true;
  }
}

size_t espnow_devices_snapshot(espnow_device_info_t *snapshot,
                               size_t capacity) {
  if (snapshot == NULL || capacity == 0) {
    return 0;
  }

  taskENTER_CRITICAL(&devices_lock);
  const size_t count = device_count < capacity ? device_count : capacity;
  memcpy(snapshot, devices, count * sizeof(*snapshot));
  taskEXIT_CRITICAL(&devices_lock);
  return count;
}


bool espnow_room_sensor_snapshot(room_sensor_sample_t *sample)
{
  if (sample == NULL) {
    return false;
  }

  taskENTER_CRITICAL(&devices_lock);
  const bool available = room_sample_available;
  if (available) {
    *sample = room_sample;
  }
  taskEXIT_CRITICAL(&devices_lock);
  return available;
}
