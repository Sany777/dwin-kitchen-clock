#include "dwin_service_payload.h"
#include "parser.h"
#include "math_utils.h"
#include "string_utils.h"

#include <float.h>
#include <math.h>
#include <string.h>

static bool json_number_in_range(const cJSON *value, double minimum, double maximum)
{
    return cJSON_IsNumber(value) && isfinite(value->valuedouble) &&
           value->valuedouble >= minimum && value->valuedouble <= maximum;
}

static bool json_read_float(const cJSON *object, const char *key, float *output)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!json_number_in_range(value, -(double)FLT_MAX, (double)FLT_MAX)) {
        return false;
    }
    *output = (float)value->valuedouble;
    return true;
}

static void parse_sun_time(const cJSON *value, uint8_t *hour, uint8_t *minute)
{
    _Static_assert(sizeof(time_t) >= sizeof(int64_t), "Forecast requires 64-bit time_t");
    if (!cJSON_IsNumber(value) || !(value->valuedouble >= 0.0 && value->valuedouble < 0x1p63)) {
        return;
    }
    const int64_t seconds = (int64_t)value->valuedouble;
    const time_t timestamp = (time_t)seconds;
    struct tm time_info;
    if ((double)seconds == value->valuedouble && localtime_r(&timestamp, &time_info) != NULL) {
        *hour = (uint8_t)time_info.tm_hour;
        *minute = (uint8_t)time_info.tm_min;
    }
}

static void parse_current_weather(const cJSON *item, weather_data_t *forecast)
{
    const cJSON *conditions = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(item, "weather"), 0);
    const cJSON *weather_id = cJSON_GetObjectItemCaseSensitive(conditions, "id");
    const cJSON *description = cJSON_GetObjectItemCaseSensitive(conditions, "description");
    const cJSON *system = cJSON_GetObjectItemCaseSensitive(item, "sys");
    const cJSON *period = cJSON_GetObjectItemCaseSensitive(system, "pod");
    const bool is_night = cJSON_IsString(period) && period->valuestring != NULL && period->valuestring[0] == 'n';

    if (json_number_in_range(weather_id, 0.0, (double)UINT16_MAX)) {
        const uint16_t id = (uint16_t)weather_id->valuedouble;
        if ((double)id == weather_id->valuedouble) {
            forecast->weather_pic = (uint8_t)get_pic(id, is_night);
        }
    }
    if (cJSON_IsString(description) && description->valuestring != NULL) {
        (void)copy_bounded_string(forecast->description, sizeof(forecast->description),
                                  description->valuestring, strlen(description->valuestring) + 1U);
    }
}

static void parse_forecast_entry(const cJSON *item, weather_data_t *forecast, size_t index)
{
    const cJSON *measurements = cJSON_GetObjectItemCaseSensitive(item, "main");
    const cJSON *probability = cJSON_GetObjectItemCaseSensitive(item, "pop");
    const cJSON *wind = cJSON_GetObjectItemCaseSensitive(item, "wind");
    if (json_number_in_range(probability, 0.0, 1.0)) {
        forecast->pop[index] = (uint8_t)(probability->valuedouble * 100.0);
    }
    (void)json_read_float(measurements, "temp", &forecast->temp[index]);
    if (json_read_float(measurements, "feels_like", &forecast->feels_like[index])) {
        forecast->feels_like_mask |= (uint8_t)(1U << index);
    }
    (void)json_read_float(wind, "speed", &forecast->wind_speed[index]);
}

bool dwin_parse_weather_forecast(const cJSON *json, weather_data_t *forecast)
{
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(json, "list");
    const cJSON *first_entry = cJSON_GetArrayItem(list, 0);
    if (!cJSON_IsArray(list) || !cJSON_IsObject(first_entry)) {
        return false;
    }
    const cJSON *measurements = cJSON_GetObjectItemCaseSensitive(first_entry, "main");
    if (!json_read_float(measurements, "temp", &forecast->outdoor)) {
        return false;
    }
    const cJSON *city = cJSON_GetObjectItemCaseSensitive(json, "city");
    parse_sun_time(cJSON_GetObjectItemCaseSensitive(city, "sunrise"), &forecast->sunrise_hour, &forecast->sunrise_min);
    parse_sun_time(cJSON_GetObjectItemCaseSensitive(city, "sunset"), &forecast->sunset_hour, &forecast->sunset_min);
    parse_current_weather(first_entry, forecast);
    const cJSON *slot = cJSON_GetObjectItemCaseSensitive(first_entry, "dt");
    forecast->first_slot_epoch = 0;
    if (json_number_in_range(slot, 1.0, (double)UINT32_MAX)) {
        const uint32_t seconds = (uint32_t)slot->valuedouble;
        if ((double)seconds == slot->valuedouble) {
            forecast->first_slot_epoch = (int64_t)seconds;
        }
    }

    memset(forecast->pop, 0, sizeof(forecast->pop));
    memset(forecast->temp, 0, sizeof(forecast->temp));
    memset(forecast->feels_like, 0, sizeof(forecast->feels_like));
    memset(forecast->wind_speed, 0, sizeof(forecast->wind_speed));

    forecast->forecast_count = 0U;
    forecast->feels_like_mask = 0U;
    const cJSON *entry = first_entry;
    for (size_t i = 0U; i < NUMBER_DATA_WEATHER && cJSON_IsObject(entry); i++) {
        parse_forecast_entry(entry, forecast, i);
        forecast->forecast_count++;
        entry = entry->next;
    }
    return true;
}

static bool get_currency_rate(const cJSON *item, const char *key, float *value)
{
    const cJSON *rate = cJSON_GetObjectItemCaseSensitive(item, key);
    if (!cJSON_IsString(rate) || rate->valuestring == NULL ||
        !parse_float_string(rate->valuestring, value)) {
        return false;
    }
    return *value > 0.0f;
}

static bool parse_currency_pair(const cJSON *item, float *buy, float *sale)
{
    return get_currency_rate(item, "buy", buy) && get_currency_rate(item, "sale", sale);
}

bool dwin_parse_currency_rates(const cJSON *json, currency_t *rates)
{
    if (!cJSON_IsArray(json)) {
        return false;
    }

    bool have_usd = false;
    bool have_eur = false;
    const cJSON *item;
    cJSON_ArrayForEach(item, json) {
        const cJSON *code = cJSON_GetObjectItemCaseSensitive(item, "ccy");
        if (!cJSON_IsString(code) || code->valuestring == NULL) {
            continue;
        }
        if (strcmp(code->valuestring, "USD") == 0) {
            have_usd = parse_currency_pair(item, &rates->usd_bay, &rates->usd_sale);
        } else if (strcmp(code->valuestring, "EUR") == 0) {
            have_eur = parse_currency_pair(item, &rates->eur_bay, &rates->eur_sale);
        }
    }
    return have_usd && have_eur;
}
