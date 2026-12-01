#pragma once

/* Numeric values from ESP-IDF 5.4's wifi_auth_mode_t. */
enum {
    WIFI_AUTH_OPEN            = 0,
    WIFI_AUTH_WEP             = 1,
    WIFI_AUTH_WPA_PSK         = 2,
    WIFI_AUTH_WPA2_PSK        = 3,
    WIFI_AUTH_WPA_WPA2_PSK    = 4,
    WIFI_AUTH_WPA2_ENTERPRISE = 5,
    WIFI_AUTH_WPA3_PSK        = 6,
    WIFI_AUTH_OWE             = 9,
};

#include "esp_err.h"
#include "esp_event.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP } wifi_mode_t;
typedef enum { WIFI_IF_STA, WIFI_IF_AP } wifi_interface_t;
enum {
    WIFI_EVENT_STA_START, WIFI_EVENT_STA_STOP, WIFI_EVENT_STA_DISCONNECTED,
    WIFI_EVENT_AP_START, WIFI_EVENT_AP_STOP, WIFI_EVENT_AP_STACONNECTED,
    WIFI_EVENT_AP_STADISCONNECTED, IP_EVENT_STA_GOT_IP
};
#define WPA3_SAE_PWE_BOTH 3

ESP_EVENT_DECLARE_BASE(WIFI_EVENT);
ESP_EVENT_DECLARE_BASE(IP_EVENT);

typedef union {
    struct {
        uint8_t ssid[32];
        uint8_t password[64];
        uint8_t max_connection;
        int authmode;
        uint8_t channel;
        uint8_t ssid_len;
    } ap;
    struct {
        uint8_t ssid[32];
        uint8_t password[64];
        struct {
            int authmode;
        } threshold;
        int sae_pwe_h2e;
    } sta;
} wifi_config_t;

esp_err_t esp_wifi_set_mode(wifi_mode_t mode);
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *config);
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_stop(void);

enum { WIFI_REASON_NO_AP_FOUND = 201, WIFI_REASON_HANDSHAKE_TIMEOUT = 204 };
typedef struct { uint8_t reason; } wifi_event_sta_disconnected_t;
typedef struct { uint8_t mac[6]; } wifi_event_ap_staconnected_t;
typedef struct { uint8_t mac[6]; } wifi_event_ap_stadisconnected_t;
esp_err_t esp_wifi_connect(void);

typedef struct {
    uint8_t ssid[33];
    uint8_t primary;
    int8_t rssi;
    int authmode;
} wifi_ap_record_t;

typedef struct wifi_scan_config wifi_scan_config_t;
esp_err_t esp_wifi_clear_ap_list(void);
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block);
esp_err_t esp_wifi_scan_get_ap_num(uint16_t *count);
esp_err_t esp_wifi_scan_get_ap_records(uint16_t *count, wifi_ap_record_t *records);
