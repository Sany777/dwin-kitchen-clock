#include "web_dashboard.h"
#include "cJSON.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    const agenda_event_t event = {.title = "Dinner \"home\"", .hour = 18, .minute = 5, .minutes_until = 9};
    web_dashboard_t state = {
        .firmware = "host",
        .city = "Kyiv",
        .clock = "17:56:00",
        .weather_description = "Cloudy",
        .weather_age_s = -1,
        .currency_age_s = -1,
        .room_age_s = 12,
        .room_c = -4.25f,
        .room_humidity = 56.5f,
        .timer_s = 83,
        .station_connected = false,
        .events = &event,
        .event_count = 1U,
    };
    char response[WEB_DASHBOARD_JSON_CAPACITY];
    assert(web_dashboard_json(&state, response, sizeof(response)));
    cJSON *root = cJSON_Parse(response);
    assert(root != NULL);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(root, "version")) == 1);
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(root, "timer_s")) == 83);
    assert(cJSON_IsFalse(cJSON_GetObjectItem(root, "station_connected")));
    const cJSON *weather = cJSON_GetObjectItem(root, "weather");
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(weather, "age_s")) == -1);
    assert(cJSON_GetObjectItem(weather, "temperature_c") == NULL);
    const cJSON *room = cJSON_GetObjectItem(root, "room");
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(room, "temperature_c")) == -4.25);
    const cJSON *events = cJSON_GetObjectItem(root, "events");
    assert(cJSON_GetArraySize(events) == 1);
    const char *title = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetArrayItem(events, 0), "title"));
    assert(title != NULL && strcmp(title, event.title) == 0);
    cJSON_Delete(root);
    assert(!web_dashboard_json(&state, response, 5));
    state.events = NULL;
    assert(!web_dashboard_json(&state, response, sizeof(response)));
    return 0;
}
