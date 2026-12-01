#pragma once 
#include "dwin_common.h"
#include <string.h>
#include <sys/time.h>

void show_screen(int32_t key, const void *data_send, const size_t size_data);
void show_screen_for(uint8_t screen, int32_t key, const void *data_send, size_t size_data);
typedef struct {
    uint8_t weather_picture;
    bool weather_visible;
    bool rates_visible;
} dwin_panel_cache_t;

dwin_panel_cache_t dwin_help_get_panel_cache(const dwin_data_t *main_data);
const char *get_data_from_uri( const char *uri_str, 
                                const char *base_path);
bool notification_alarm(const dwin_data_t *main_data, 
                            const struct tm* cur_time, 
                            const bool alarm);
const char *get_chip(int model_id);
void wifi_dwin_set_timezone(int hour);
void set_time_tv(struct timeval *tv);
void wifi_dwin_set_time_tm(struct tm *timeptr);
void dwin_local_time(time_t timestamp, struct tm *local_time);
void wifi_dwin_get_time_tm(struct tm *local_time);
void dwin_apply_time_brightness(const struct tm *local_time);
void set_dwin_clock();
void dwin_help_init_currency_val(dwin_data_t *main_data);
