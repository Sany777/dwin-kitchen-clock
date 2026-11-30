#pragma once

#include "agenda.h"
#include <stdint.h>

#define WEB_DASHBOARD_JSON_CAPACITY 1400

typedef struct {
    const char *firmware;
    const char *city;
    const char *weather_description;
    const char *clock;
    int64_t uptime_s;
    uint32_t free_heap_bytes;
    int64_t weather_age_s;
    int64_t currency_age_s;
    int64_t room_age_s;
    int64_t timer_s;
    int rain_probability;
    float outdoor_c;
    float room_c;
    float room_humidity;
    float usd_uah;
    float eur_uah;
    bool station_connected;
    const agenda_event_t *events;
    size_t event_count;
} web_dashboard_t;

bool web_dashboard_json(const web_dashboard_t *state, char *output, int capacity);
