#pragma once

#include "esp_err.h"
#include <stdint.h>

#define ESP_NOW_ETH_ALEN 6
#define ESP_ERR_ESPNOW_EXIST 0x306B

typedef struct {
    int8_t rssi;
} wifi_pkt_rx_ctrl_t;

typedef struct {
    uint8_t *src_addr;
    wifi_pkt_rx_ctrl_t *rx_ctrl;
} esp_now_recv_info_t;

typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t *, const uint8_t *, int);

esp_err_t esp_now_init(void);
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t callback);
