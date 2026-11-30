#include "web_dashboard.h"
#include "cJSON.h"

static bool add_weather(cJSON *root, const web_dashboard_t *state)
{
    cJSON *weather = cJSON_AddObjectToObject(root, "weather");
    if (weather == NULL || cJSON_AddStringToObject(weather, "city", state->city) == NULL ||
        cJSON_AddNumberToObject(weather, "age_s", (double)state->weather_age_s) == NULL) {
        return false;
    }
    return state->weather_age_s < 0 ||
           (cJSON_AddNumberToObject(weather, "temperature_c", state->outdoor_c) != NULL &&
            cJSON_AddStringToObject(weather, "description", state->weather_description) != NULL &&
            cJSON_AddNumberToObject(weather, "rain_percent", state->rain_probability) != NULL);
}

static bool add_measurements(cJSON *root, const web_dashboard_t *state)
{
    cJSON *room = cJSON_AddObjectToObject(root, "room");
    cJSON *rates = cJSON_AddObjectToObject(root, "rates");
    return room != NULL && rates != NULL &&
           cJSON_AddNumberToObject(room, "age_s", (double)state->room_age_s) != NULL &&
           (state->room_age_s < 0 ||
            (cJSON_AddNumberToObject(room, "temperature_c", state->room_c) != NULL &&
             cJSON_AddNumberToObject(room, "humidity_percent", state->room_humidity) != NULL)) &&
           cJSON_AddNumberToObject(rates, "age_s", (double)state->currency_age_s) != NULL &&
           (state->currency_age_s < 0 ||
            (cJSON_AddNumberToObject(rates, "usd_uah", state->usd_uah) != NULL &&
             cJSON_AddNumberToObject(rates, "eur_uah", state->eur_uah) != NULL));
}

static bool add_events(cJSON *root, const web_dashboard_t *state)
{
    cJSON *events = cJSON_AddArrayToObject(root, "events");
    if (events == NULL) {
        return false;
    }
    for (size_t i = 0U; i < state->event_count; i++) {
        const agenda_event_t *event = &state->events[i];
        cJSON *entry = cJSON_CreateObject();
        if (entry == NULL) {
            return false;
        }
        if (!cJSON_AddItemToArray(events, entry)) {
            cJSON_Delete(entry);
            return false;
        }
        if (cJSON_AddStringToObject(entry, "title", event->title) == NULL ||
            cJSON_AddNumberToObject(entry, "hour", event->hour) == NULL ||
            cJSON_AddNumberToObject(entry, "minute", event->minute) == NULL ||
            cJSON_AddNumberToObject(entry, "in_min", event->minutes_until) == NULL) {
            return false;
        }
    }
    return true;
}

static bool add_overview(cJSON *root, const web_dashboard_t *state)
{
    return cJSON_AddNumberToObject(root, "version", 1) != NULL &&
           cJSON_AddStringToObject(root, "clock", state->clock) != NULL &&
           cJSON_AddStringToObject(root, "firmware", state->firmware) != NULL &&
           cJSON_AddBoolToObject(root, "station_connected", state->station_connected) != NULL &&
           cJSON_AddNumberToObject(root, "uptime_s", (double)state->uptime_s) != NULL &&
           cJSON_AddNumberToObject(root, "free_heap_bytes", state->free_heap_bytes) != NULL &&
           cJSON_AddNumberToObject(root, "timer_s", (double)state->timer_s) != NULL;
}

bool web_dashboard_json(const web_dashboard_t *state, char *output, int capacity)
{
    if (state == NULL || output == NULL || capacity <= 0 || state->event_count > 2U ||
        (state->event_count != 0U && state->events == NULL)) {
        return false;
    }
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return false;
    }
    const bool success = add_overview(root, state) && add_weather(root, state) &&
                         add_measurements(root, state) && add_events(root, state) &&
                         cJSON_PrintPreallocated(root, output, capacity, false);
    cJSON_Delete(root);
    return success;
}
