#pragma once

#include "esp_now.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint8_t mac[ESP_NOW_ETH_ALEN];
  int8_t rssi;
  int64_t last_seen_us;
} espnow_device_info_t;

typedef struct {
  uint8_t mac[ESP_NOW_ETH_ALEN];
  int16_t temperature_centi_c;
  uint16_t humidity_centi_percent;
  int64_t updated_at_us;
} room_sensor_sample_t;

#define ROOM_SENSOR_MAX_AGE_US INT64_C(180000000)

bool espnow_room_sensor_snapshot(room_sensor_sample_t *sample);
void espnow_devices_init(void);
size_t espnow_devices_snapshot(espnow_device_info_t *devices, size_t capacity);
