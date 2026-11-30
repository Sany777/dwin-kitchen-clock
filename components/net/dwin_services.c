#include "dwin_services.h"
#include "parser.h"
#include "dwin_help.h"
#include "dwin_timer.h"
#include "math_utils.h"
#include "string_utils.h"
#include "esp_timer.h"
#include "cJSON.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <sys/param.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"

#define HTTP_REQUEST_TIMEOUT_MS 8000

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} http_response_buf_t;

static char local_response_buffer[CLIENT_BUF_LEN];
static char url_buf[SIZE_URL_BUF];
static uint8_t weather_fail_streak;
static int64_t next_station_attempt_us;

typedef struct {
    int32_t day_key;
    float usd_open;
    float eur_open;
} currency_day_baseline_t;

static currency_day_baseline_t currency_day_baseline;
static bool currency_day_baseline_loaded;

size_t
dwin_services_weather_retry_delay_sec(void)
{
    static const size_t backoff_sec[] = {30, 60, 300, 900};
    const size_t max_idx = sizeof(backoff_sec) / sizeof(backoff_sec[0]) - 1;
    const size_t idx = weather_fail_streak > max_idx ? max_idx : weather_fail_streak;
    return backoff_sec[idx];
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

static esp_err_t
http_event_handler(esp_http_client_event_t *evt)
{
    http_response_buf_t *resp = (http_response_buf_t *)evt->user_data;
    if (resp == NULL || resp->buf == NULL || resp->cap == 0) {
        return ESP_OK;
    }
    switch (evt->event_id) {
    case HTTP_EVENT_ON_CONNECTED:
        resp->len = 0;
        resp->buf[0] = '\0';
        break;
    case HTTP_EVENT_ON_DATA:
        if (evt->data != NULL && evt->data_len > 0 && resp->len + 1 < resp->cap) {
            const size_t avail = resp->cap - 1 - resp->len;
            const size_t copy_len = MIN((size_t)evt->data_len, avail);
            memcpy(resp->buf + resp->len, evt->data, copy_len);
            resp->len += copy_len;
            resp->buf[resp->len] = '\0';
        }
        break;
    default:
        break;
    }
    return ESP_OK;
}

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

static void parse_forecast_hour(const cJSON *item, weather_data_t *forecast)
{
    const cJSON *date = cJSON_GetObjectItemCaseSensitive(item, "first_slot_hourt");
    if (cJSON_IsString(date) && date->valuestring != NULL &&
        strlen(date->valuestring) >= SHIFT_DT_TX + 2U) {
        const char tens = date->valuestring[SHIFT_DT_TX];
        const char units = date->valuestring[SHIFT_DT_TX + 1U];
        if (tens >= '0' && tens <= '9' && units >= '0' && units <= '9') {
            const int hour = (tens - '0') * 10 + (units - '0');
            if (hour < 24) {
                forecast->first_slot_hour = (uint8_t)hour;
            }
        }
    }
}

static void parse_current_weather(const cJSON *item, weather_data_t *forecast)
{
    parse_forecast_hour(item, forecast);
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
    const cJSON *measurements = cJSON_GetObjectItemCaseSensitive(item, "main");
    (void)json_read_float(measurements, "temp", &forecast->outdoor);
}

static void parse_forecast_entry(const cJSON *item, weather_data_t *forecast, size_t index)
{
    const cJSON *measurements = cJSON_GetObjectItemCaseSensitive(item, "main");
    const cJSON *probability = cJSON_GetObjectItemCaseSensitive(item, "pop");
    const cJSON *humidity = cJSON_GetObjectItemCaseSensitive(measurements, "humidity");
    const cJSON *wind = cJSON_GetObjectItemCaseSensitive(item, "wind");
    if (json_number_in_range(probability, 0.0, 1.0)) {
        forecast->pop[index] = (uint8_t)(probability->valuedouble * 100.0);
    }
    if (json_number_in_range(humidity, 0.0, 100.0)) {
        const uint8_t percent = (uint8_t)humidity->valuedouble;
        if ((double)percent == humidity->valuedouble) {
            forecast->humidity[index] = percent;
        }
    }
    (void)json_read_float(measurements, "temp", &forecast->temp[index]);
    (void)json_read_float(measurements, "feels_like", &forecast->feels_like[index]);
    (void)json_read_float(wind, "speed", &forecast->wind_speed[index]);
}

static bool parse_weather_forecast(const cJSON *json, weather_data_t *forecast)
{
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(json, "list");
    const cJSON *first_entry = cJSON_GetArrayItem(list, 0);
    if (!cJSON_IsArray(list) || !cJSON_IsObject(first_entry)) {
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
    memset(forecast->humidity, 0, sizeof(forecast->humidity));
    memset(forecast->temp, 0, sizeof(forecast->temp));
    memset(forecast->feels_like, 0, sizeof(forecast->feels_like));
    memset(forecast->wind_speed, 0, sizeof(forecast->wind_speed));

    const cJSON *entry = first_entry;
    for (size_t i = 0U; i < NUMBER_DATA_WEATHER && entry != NULL; i++) {
        parse_forecast_entry(entry, forecast, i);
        entry = entry->next;
    }
    return true;
}

static void record_weather_failure(void)
{
    if (weather_fail_streak < UINT8_MAX) {
        weather_fail_streak++;
    }
}

void
weather_client_get_weather(dwin_data_t *main_data, uint8_t key)
{
    (void)key;
    const EventBits_t station_bits = xEventGroupGetBits(dwin_event_group);
    xEventGroupClearBits(dwin_event_group, BIT_RESPONSE_400_SERVER);
    if (station_bits & BIT_DENIED_STA) {
        ESP_LOGW("Weather", "Skipping request: station mode is disabled");
        goto st_1;
    }
    if (strnlen(api_KEY, SIZE_BUF) != SIZE_API) {
        ESP_LOGW("Weather", "API key is missing or has an invalid length");
        if (!(station_bits & BIT_WRONG_API_KEY)) {
            xEventGroupSetBits(dwin_event_group, BIT_WRONG_API_KEY);
        }
        goto st_1;
    } else if (station_bits & BIT_WRONG_API_KEY) {
        xEventGroupClearBits(dwin_event_group, BIT_WRONG_API_KEY);
    }
    if (strnlen(name_CITY, SIZE_BUF) == 0) {
        ESP_LOGW("Weather", "City is not configured");
        goto st_1;
    }
    if (!(station_bits & BIT_CON_STA_OK)) {
        const EventBits_t state = xEventGroupSetBits(dwin_event_group, BIT_WEATHER_PENDING);
        if (!(state & BIT_CON_STA_OK)) {
            const int64_t now = esp_timer_get_time();
            if (now >= next_station_attempt_us) {
                next_station_attempt_us = now + INT64_C(30000000);
                dwin_timer_set_new_command(RECONNECT_STA);
            }
            goto st_1;
        }
    }
    xEventGroupClearBits(dwin_event_group, BIT_WEATHER_PENDING);
    next_station_attempt_us = 0;
    memset(url_buf, 0, SIZE_URL_BUF);
    memset(local_response_buffer, 0, CLIENT_BUF_LEN);
    http_response_buf_t resp = {
        .buf = local_response_buffer,
        .len = 0,
        .cap = CLIENT_BUF_LEN,
    };
    snprintf(url_buf, SIZE_URL_BUF, "%s%s%s%s", FIRST_URL, name_CITY, SECOND_URL, api_KEY);
    esp_http_client_config_t config = {.url           = url_buf,
                                       .event_handler = http_event_handler,
                                       .user_data     = &resp,
                                       .method        = HTTP_METHOD_GET,
                                       .timeout_ms    = HTTP_REQUEST_TIMEOUT_MS,
                                       .buffer_size   = CLIENT_BUF_LEN,
                                       .auth_type     = HTTP_AUTH_TYPE_NONE,
                                       .crt_bundle_attach = esp_crt_bundle_attach};
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE("Weather", "Could not create HTTP client");
        record_weather_failure();
        goto st_1;
    }
    esp_err_t request_result = esp_http_client_perform(client);
    if (request_result != ESP_OK) {
        ESP_LOGW("Weather", "Request failed: %s", esp_err_to_name(request_result));
        record_weather_failure();
        goto st_3;
    }
    const int status_code = esp_http_client_get_status_code(client);
    if (status_code != 200) {
        ESP_LOGW("Weather", "Server returned HTTP %d", status_code);
        record_weather_failure();
        goto st_3;
    }
    if (resp.len == 0) {
        ESP_LOGW("Weather", "Server returned an empty response");
        record_weather_failure();
        goto st_3;
    }
    cJSON *json = cJSON_Parse(local_response_buffer);
    if (json == NULL) {
        ESP_LOGW("Weather", "Could not parse server response as JSON");
        xEventGroupSetBits(dwin_event_group, BIT_RESPONSE_400_SERVER);
        goto st_3;
    }

    if (dwin_data_mutex != NULL) {
        xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    }
    weather_data_t forecast = main_data->weather_data;
    if (dwin_data_mutex != NULL) {
        xSemaphoreGive(dwin_data_mutex);
    }
    if (parse_weather_forecast(json, &forecast)) {
        forecast.updated_at_us = esp_timer_get_time();
        if (dwin_data_mutex != NULL) {
            xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
        }
        main_data->weather_data = forecast;
        if (dwin_data_mutex != NULL) {
            xSemaphoreGive(dwin_data_mutex);
        }
        weather_fail_streak = 0;
        xEventGroupSetBits(dwin_event_group, BIT_WEATHER_OK);
    } else {
        record_weather_failure();
        ESP_LOGW("Weather", "Response did not contain forecast data");
    }
    cJSON_Delete(json);

st_3:
    esp_http_client_cleanup(client);
st_1:
    dwin_timer_set_new_command(UPDATE_WEATHER_COMPLETE);
}

static void
set_currency_state(dwin_data_t *main_data, float newUsd, float newEur)
{
    const EventBits_t bits = xEventGroupGetBits(dwin_event_group);
    struct tm local_time;
    wifi_dwin_get_time_tm(&local_time);
    if (!(bits & BIT_IS_TIME) || local_time.tm_year < 120) {
        usd_State = NO_CHANGE;
        eur_State = NO_CHANGE;
        ESP_LOGI("Currency", "Valid local time unavailable; trend pending");
        return;
    }

    const int32_t day_key = (local_time.tm_year + 1900) * 1000 + local_time.tm_yday;
    if (!currency_day_baseline_loaded) {
        currency_day_baseline_loaded = true;
        nvs_handle_t handle;
        if (nvs_open("nvs", NVS_READONLY, &handle) == ESP_OK) {
            size_t size = sizeof(currency_day_baseline);
            if (nvs_get_blob(handle, "fxday", &currency_day_baseline, &size) != ESP_OK ||
                size != sizeof(currency_day_baseline)) {
                memset(&currency_day_baseline, 0, sizeof(currency_day_baseline));
            }
            nvs_close(handle);
        }
    }

    if (currency_day_baseline.day_key != day_key ||
        currency_day_baseline.usd_open <= 0.0f ||
        currency_day_baseline.eur_open <= 0.0f) {
        currency_day_baseline = (currency_day_baseline_t){
            .day_key = day_key,
            .usd_open = newUsd,
            .eur_open = newEur,
        };
        nvs_handle_t handle;
        if (nvs_open("nvs", NVS_READWRITE, &handle) == ESP_OK) {
            if (nvs_set_blob(handle, "fxday", &currency_day_baseline,
                             sizeof(currency_day_baseline)) == ESP_OK) {
                nvs_commit(handle);
            }
            nvs_close(handle);
        }
        usd_State = NO_CHANGE;
        eur_State = NO_CHANGE;
        ESP_LOGI("Currency", "Daily baseline set: USD %.4f EUR %.4f",
                 newUsd, newEur);
        return;
    }

    usd_State = newUsd > currency_day_baseline.usd_open ? GO_UP :
                newUsd < currency_day_baseline.usd_open ? GO_DOWN : NO_CHANGE;
    eur_State = newEur > currency_day_baseline.eur_open ? GO_UP :
                newEur < currency_day_baseline.eur_open ? GO_DOWN : NO_CHANGE;
    ESP_LOGI("Currency", "USD %.4f/%s EUR %.4f/%s (daily open %.4f/%.4f)",
             newUsd, usd_State == GO_UP ? "up" : usd_State == GO_DOWN ? "down" : "same",
             newEur, eur_State == GO_UP ? "up" : eur_State == GO_DOWN ? "down" : "same",
             currency_day_baseline.usd_open, currency_day_baseline.eur_open);
}

void
weather_client_get_currency(dwin_data_t *main_data)
{
    EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);

    DWIN_IF_FALSE_GOTO(xEventGroup & BIT_CON_STA_OK, _end);
    memset(local_response_buffer, 0, CLIENT_BUF_LEN);
    http_response_buf_t resp = {
        .buf = local_response_buffer,
        .len = 0,
        .cap = CLIENT_BUF_LEN,
    };
    esp_http_client_config_t config = {.url           = SIMPLE_PRIVAT_API,
                                       .event_handler = http_event_handler,
                                       .user_data     = &resp,
                                       .method        = HTTP_METHOD_GET,
                                       .timeout_ms    = HTTP_REQUEST_TIMEOUT_MS,
                                       .buffer_size   = CLIENT_BUF_LEN,
                                       .auth_type     = HTTP_AUTH_TYPE_NONE,
                                       .crt_bundle_attach = esp_crt_bundle_attach};

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return;
    }

    if (esp_http_client_perform(client) == ESP_OK && resp.len > 0) {
        {
            cJSON *json = cJSON_Parse(local_response_buffer);
            if (cJSON_IsArray(json)) {
                int array_size    = cJSON_GetArraySize(json);
                float new_usd_bay = 0, new_usd_sale = 0, new_eur_bay = 0, new_eur_sale = 0;
                bool found_usd = false, found_eur = false;
                for (int i = 0; i < array_size; i++) {
                    cJSON *item = cJSON_GetArrayItem(json, i);
                    cJSON *ccy  = cJSON_GetObjectItemCaseSensitive(item, "ccy");
                    if (cJSON_IsString(ccy) && ccy->valuestring != NULL) {
                        if (strcmp(ccy->valuestring, "USD") == 0) {
                            found_usd = get_currency_rate(item, "buy", &new_usd_bay) &&
                                        get_currency_rate(item, "sale", &new_usd_sale);
                        } else if (strcmp(ccy->valuestring, "EUR") == 0) {
                            found_eur = get_currency_rate(item, "buy", &new_eur_bay) &&
                                        get_currency_rate(item, "sale", &new_eur_sale);
                        }
                    }
                }
                if (found_usd && found_eur) {
                    set_currency_state(main_data, new_usd_sale, new_eur_sale);
                    if (dwin_data_mutex != NULL) {
                        xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
                    }
                    usd_Bay  = new_usd_bay;
                    usd_Sale = new_usd_sale;
                    eur_Bay  = new_eur_bay;
                    eur_Sale = new_eur_sale;
                    main_data->cur_value.updated_at_us = esp_timer_get_time();
                    if (dwin_data_mutex != NULL) {
                        xSemaphoreGive(dwin_data_mutex);
                    }
                    dwin_timer_set_periodic_event(UPDATE_CURRENCY, 60 * 60,
                                                  RELOAD_COUNT);
                }
            }
            cJSON_Delete(json);
        }
    }

    esp_http_client_cleanup(client);
    dwin_timer_set_new_command(UPDATE_DATA_COMPLETE);
    return;
_end:
    return;
}
