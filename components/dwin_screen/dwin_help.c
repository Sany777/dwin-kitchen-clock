#include "dwin_help.h"
#include "dwin_drivers.h"
#include "dwin_timer.h"
#include "freshness_utils.h"
#include "string_utils.h"
#include "esp_timer.h"
#include <stdlib.h>
bool notification_alarm(const dwin_data_t *main_data, 
                            const struct tm* cur_time, 
                            const bool alarm)
{
    bool signal = false, is_notif = false;
    const int wday = cur_time->tm_wday;
    uint8_t notif_hour, notif_min, cur_hour, cur_min;
    cur_hour = cur_time->tm_hour;
    cur_min = cur_time->tm_min;
    if(IS_DAY_ACTIVE(wday)){
        for(int notif=0; notif<NOTIF_PER_DAY && !is_notif; notif++){
            if(IS_NOTIF_ACTIVE(notif, wday)){
                notif_hour = VALUE_NOTIF_HOUR(notif, wday);
                notif_min = VALUE_NOTIF_MIN(notif, wday);
                if(cur_hour == notif_hour){
                    if(cur_min == notif_min){
                        signal = true;
                    }
                    if (notif_min <= (cur_min + MIN_BEFORE_NOTIFICATION)
                                && notif_min >= cur_min)
                    {
                        is_notif = true;
                    }
                } else if((cur_hour+1) == notif_hour 
                            && (notif_min+60) < 
                                (MIN_BEFORE_NOTIFICATION+cur_min))
                {
                    is_notif = true;
                }                             
            }
        }
    }
    if(alarm 
        && cur_hour >= 6 
        && cur_hour <= 23 
        && (signal || cur_min == 0))
    {
        dwin_sound_buzzer(cur_hour == 7 
                    || cur_hour == 12 
                    || cur_hour == 18 
                    || signal
                        ? LOUD_BUZZER
                        : NORMAL_BUZZER);
    }
        
    return is_notif;
}


void show_screen_for(uint8_t screen, int32_t key, const void *data_send, size_t size_data)
{
    const uint32_t generation = cur_view_generation;
    if (screen != cur_screen_id) {
        return;
    }
    show_queue_data_t to_send = {
        .command = key,
        .screen_id = screen,
        .view_generation = generation,
        .queued_at_us = esp_timer_get_time(),
    };
    if (size_data != 0U && data_send != NULL && size_data <= sizeof(to_send.data)) {
        memcpy(to_send.data, data_send, size_data);
    }
    if (xQueueSend(show_queue, &to_send, 0) != pdTRUE) {
        ESP_LOGW("DWIN", "Display queue full; dropped command %ld for screen %u",
                 (long)key, screen);
    }
}

void show_screen(int32_t key, const void *data_send, size_t size_data)
{
    show_screen_for(cur_screen_id, key, data_send, size_data);
}

dwin_panel_cache_t dwin_help_get_panel_cache(const dwin_data_t *main_data)
{
    xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    const int64_t weather_updated_at = main_data->weather_data.updated_at_us;
    const int64_t rates_updated_at = main_data->cur_value.updated_at_us;
    const uint8_t picture = main_data->weather_data.weather_pic;
    xSemaphoreGive(dwin_data_mutex);

    const int64_t now_us = esp_timer_get_time();
    const bool weather_visible = dwin_panel_sample_is_current(weather_updated_at, now_us);
    return (dwin_panel_cache_t){
        .weather_picture = weather_visible ? picture : NO_WEATHER_PIC,
        .weather_visible = weather_visible,
        .rates_visible = dwin_panel_sample_is_current(rates_updated_at, now_us),
    };
}

void wifi_dwin_set_timezone(int offset)
{
    EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);
    if(xEventGroup&BIT_SNTP_ALLOW){
        if(offset < 24 && offset > -24){
            char env_format[sizeof(TIME_ZONA_FORMAT)+4];
            snprintf(env_format, sizeof(env_format),
                     "EET%+dEEST,M3.5.0/3,M10.5.0/4", offset);
            setenv("TZ", env_format, 1);
            tzset();
        }
    } else {
        unsetenv("TZ");
    }
}


void dwin_apply_time_brightness(const struct tm *local_time)
{
    static bool night;
    const bool is_night = local_time->tm_hour < 6;
    if (is_night != night) {
        dwin_set_brightness(is_night ? 30 : 100);
        night = is_night;
    }
}

void dwin_local_time(time_t timestamp, struct tm *local_time)
{
    if (localtime_r(&timestamp, local_time) == NULL) {
        *local_time = (struct tm){0};
        return;
    }
    local_time->tm_wday = (local_time->tm_wday + 6) % SIZE_WEEK;
}

void wifi_dwin_get_time_tm(struct tm *local_time)
{
    dwin_local_time(time(NULL), local_time);
}

void set_time_tv(struct timeval *tv)
{
    settimeofday(tv, NULL);
    xEventGroupSetBits(dwin_event_group, BIT_IS_TIME);
    dwin_timer_set_new_command(UPDATE_TIME_COMPLETE);
}

void set_dwin_clock()
{
    struct tm cur_tm;
    wifi_dwin_get_time_tm(&cur_tm);
    dwin_clock_set(&cur_tm);
}

void wifi_dwin_set_time_tm(struct tm *timeptr)
{
    if(timeptr->tm_year >= 123 && timeptr->tm_year < 223){
        time_t time = mktime(timeptr);
        struct timeval tv = {
            .tv_sec = time,
        };
        set_time_tv(&tv);
        dwin_clock_set(timeptr);
    }
}

const char *get_data_from_uri(const char *uri_str, 
                                const char *base_path)
{
    return uri_get_suffix(uri_str, base_path, MAX_URI_LEN);
}

const char *get_chip(int model_id)
{
    switch(model_id){
        case 1: return "ESP32";
        case 2: return "ESP32-S2";
        case 3: return "ESP32-S3";
        case 5: return "ESP32-C3";
        case 6: return "ESP32-H2";
        case 12: return "ESP32-C2";
        default: break;
    }
    return "uknown";
}


void dwin_help_init_currency_val(dwin_data_t *main_data)
{
    usd_Sale = DWIN_NO_DATA;
    eur_Sale = DWIN_NO_DATA;
    usd_Bay = DWIN_NO_DATA;
    eur_Bay = DWIN_NO_DATA;
    main_data->cur_value.updated_at_us = 0;
}
