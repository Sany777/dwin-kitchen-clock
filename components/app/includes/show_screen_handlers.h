#pragma once

#include "dwin_common.h"
#include "esp_wifi.h"

typedef struct {
    const wifi_ap_record_t *records;
    uint8_t count;
    uint8_t first;
} wifi_scan_view_t;

void show_info_handler(const dwin_data_t *, int32_t, void*);
void show_screen_ap(const dwin_data_t *,  int32_t,  void*);
void show_screen_ssid(const dwin_data_t *,  int32_t, void*);
void show_screen_settings(const dwin_data_t *, int32_t, void*);
void show_screen_notify(const dwin_data_t *, int32_t, void*);
void show_color_screen_handler(const dwin_data_t *, int32_t, void*);
void show_clock_handler(const dwin_data_t *, int32_t, void*);
void show_screen_main(const dwin_data_t *, int32_t, void*);
void show_screen_timer(const dwin_data_t *, int32_t, void*);
void show_screen_state(const dwin_data_t *,int32_t, void*);
void welcome();
