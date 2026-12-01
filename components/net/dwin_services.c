#include "dwin_services.h"
#include "dwin_service_payload.h"
#include "dwin_help.h"
#include "dwin_timer.h"
#include "esp_timer.h"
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

static void record_weather_failure(void)
{
    if (weather_fail_streak < UINT8_MAX) {
        weather_fail_streak++;
    }
}

typedef enum {
    HTTP_JSON_OK,
    HTTP_JSON_NO_CLIENT,
    HTTP_JSON_TRANSFER_FAILED,
    HTTP_JSON_STATUS_FAILED,
    HTTP_JSON_EMPTY,
    HTTP_JSON_MALFORMED,
} http_json_status_t;

typedef struct {
    http_json_status_t status;
    cJSON *body;
    esp_err_t transfer_error;
    int http_status;
} http_json_response_t;

static http_json_response_t read_http_json(const char *url)
{
    local_response_buffer[0] = '\0';
    http_response_buf_t buffer = {.buf = local_response_buffer, .cap = sizeof(local_response_buffer)};
    const esp_http_client_config_t config = {
        .url = url,
        .event_handler = http_event_handler,
        .user_data = &buffer,
        .method = HTTP_METHOD_GET,
        .timeout_ms = HTTP_REQUEST_TIMEOUT_MS,
        .buffer_size = CLIENT_BUF_LEN,
        .auth_type = HTTP_AUTH_TYPE_NONE,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return (http_json_response_t){.status = HTTP_JSON_NO_CLIENT};
    }

    http_json_response_t response = {0};
    response.transfer_error = esp_http_client_perform(client);
    if (response.transfer_error != ESP_OK) {
        response.status = HTTP_JSON_TRANSFER_FAILED;
    } else {
        response.http_status = esp_http_client_get_status_code(client);
        if (response.http_status != 200) {
            response.status = HTTP_JSON_STATUS_FAILED;
        } else if (buffer.len == 0U) {
            response.status = HTTP_JSON_EMPTY;
        } else {
            response.body = cJSON_Parse(buffer.buf);
            response.status = response.body != NULL ? HTTP_JSON_OK : HTTP_JSON_MALFORMED;
        }
    }
    esp_http_client_cleanup(client);
    return response;
}

static bool weather_request_allowed(const dwin_data_t *data)
{
    const EventBits_t bits = xEventGroupGetBits(dwin_event_group);
    if ((bits & BIT_DENIED_STA) != 0U) {
        ESP_LOGW("Weather", "Skipping request: station mode is disabled");
        return false;
    }
    if (strnlen(data->buf_api, sizeof(data->buf_api)) != SIZE_API) {
        ESP_LOGW("Weather", "API key is missing or has an invalid length");
        if ((bits & BIT_WRONG_API_KEY) == 0U) {
            xEventGroupSetBits(dwin_event_group, BIT_WRONG_API_KEY);
        }
        return false;
    }
    if ((bits & BIT_WRONG_API_KEY) != 0U) {
        xEventGroupClearBits(dwin_event_group, BIT_WRONG_API_KEY);
    }
    if (data->city_name[0] == '\0') {
        ESP_LOGW("Weather", "City is not configured");
        return false;
    }
    return true;
}

static bool weather_station_ready(void)
{
    if ((xEventGroupGetBits(dwin_event_group) & BIT_CON_STA_OK) == 0U) {
        const EventBits_t bits = xEventGroupSetBits(dwin_event_group, BIT_WEATHER_PENDING);
        if ((bits & BIT_CON_STA_OK) == 0U) {
            const int64_t now_us = esp_timer_get_time();
            if (now_us >= next_station_attempt_us) {
                next_station_attempt_us = now_us + INT64_C(30000000);
                dwin_timer_set_new_command(RECONNECT_STA);
            }
            return false;
        }
    }
    xEventGroupClearBits(dwin_event_group, BIT_WEATHER_PENDING);
    next_station_attempt_us = 0;
    return true;
}

static void parse_and_publish_weather(dwin_data_t *data, const cJSON *body)
{
    if (dwin_data_mutex != NULL) {
        xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    }
    weather_data_t forecast = data->weather_data;
    if (dwin_data_mutex != NULL) {
        xSemaphoreGive(dwin_data_mutex);
    }
    if (!dwin_parse_weather_forecast(body, &forecast)) {
        record_weather_failure();
        ESP_LOGW("Weather", "Response did not contain forecast data");
        return;
    }
    forecast.updated_at_us = esp_timer_get_time();
    if (dwin_data_mutex != NULL) {
        xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    }
    data->weather_data = forecast;
    if (dwin_data_mutex != NULL) {
        xSemaphoreGive(dwin_data_mutex);
    }
    weather_fail_streak = 0;
    xEventGroupSetBits(dwin_event_group, BIT_WEATHER_OK);
}

static void handle_weather_response(dwin_data_t *data, http_json_response_t response)
{
    switch (response.status) {
    case HTTP_JSON_OK:
        parse_and_publish_weather(data, response.body);
        cJSON_Delete(response.body);
        return;
    case HTTP_JSON_MALFORMED:
        ESP_LOGW("Weather", "Could not parse server response as JSON");
        xEventGroupSetBits(dwin_event_group, BIT_RESPONSE_400_SERVER);
        return;
    case HTTP_JSON_NO_CLIENT:
        ESP_LOGE("Weather", "Could not create HTTP client");
        break;
    case HTTP_JSON_TRANSFER_FAILED:
        ESP_LOGW("Weather", "Request failed: %s", esp_err_to_name(response.transfer_error));
        break;
    case HTTP_JSON_STATUS_FAILED:
        ESP_LOGW("Weather", "Server returned HTTP %d", response.http_status);
        break;
    case HTTP_JSON_EMPTY:
        ESP_LOGW("Weather", "Server returned an empty response");
        break;
    }
    record_weather_failure();
}

void weather_client_get_weather(dwin_data_t *data, uint8_t key)
{
    (void)key;
    xEventGroupClearBits(dwin_event_group, BIT_RESPONSE_400_SERVER);
    if (weather_request_allowed(data) && weather_station_ready()) {
        snprintf(url_buf, sizeof(url_buf), "%s%s%s%s", FIRST_URL, data->city_name, SECOND_URL, data->buf_api);
        handle_weather_response(data, read_http_json(url_buf));
    }
    dwin_timer_set_new_command(UPDATE_WEATHER_COMPLETE);
}

static void load_currency_baseline(void)
{
    if (currency_day_baseline_loaded) {
        return;
    }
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

static void save_currency_baseline(currency_day_baseline_t baseline)
{
    currency_day_baseline = baseline;
    nvs_handle_t handle;
    if (nvs_open("nvs", NVS_READWRITE, &handle) == ESP_OK) {
        if (nvs_set_blob(handle, "fxday", &currency_day_baseline, sizeof(currency_day_baseline)) == ESP_OK) {
            nvs_commit(handle);
        }
        nvs_close(handle);
    }
}

static currency_state_t currency_trend(float sale, float opening)
{
    if (sale > opening) {
        return GO_UP;
    }
    return sale < opening ? GO_DOWN : NO_CHANGE;
}

static const char *currency_trend_label(currency_state_t trend)
{
    if (trend == GO_UP) {
        return "up";
    }
    return trend == GO_DOWN ? "down" : "same";
}

static void set_currency_state(currency_t *rates)
{
    const EventBits_t bits = xEventGroupGetBits(dwin_event_group);
    struct tm local_time;
    wifi_dwin_get_time_tm(&local_time);
    if ((bits & BIT_IS_TIME) == 0U || local_time.tm_year < 120) {
        rates->usd_state = NO_CHANGE;
        rates->eur_state = NO_CHANGE;
        ESP_LOGI("Currency", "Valid local time unavailable; trend pending");
        return;
    }

    const int32_t day_key = (local_time.tm_year + 1900) * 1000 + local_time.tm_yday;
    load_currency_baseline();
    if (currency_day_baseline.day_key != day_key ||
        currency_day_baseline.usd_open <= 0.0f || currency_day_baseline.eur_open <= 0.0f) {
        save_currency_baseline((currency_day_baseline_t){
            .day_key = day_key,
            .usd_open = rates->usd_sale,
            .eur_open = rates->eur_sale,
        });
        rates->usd_state = NO_CHANGE;
        rates->eur_state = NO_CHANGE;
        ESP_LOGI("Currency", "Daily baseline set: USD %.4f EUR %.4f", rates->usd_sale, rates->eur_sale);
        return;
    }

    rates->usd_state = currency_trend(rates->usd_sale, currency_day_baseline.usd_open);
    rates->eur_state = currency_trend(rates->eur_sale, currency_day_baseline.eur_open);
    ESP_LOGI("Currency", "USD %.4f/%s EUR %.4f/%s (daily open %.4f/%.4f)",
             rates->usd_sale, currency_trend_label(rates->usd_state),
             rates->eur_sale, currency_trend_label(rates->eur_state),
             currency_day_baseline.usd_open, currency_day_baseline.eur_open);
}

static void publish_currency_rates(dwin_data_t *data, currency_t *rates)
{
    set_currency_state(rates);
    if (dwin_data_mutex != NULL) {
        xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    }
    rates->updated_at_us = esp_timer_get_time();
    data->cur_value = *rates;
    if (dwin_data_mutex != NULL) {
        xSemaphoreGive(dwin_data_mutex);
    }
    dwin_timer_set_periodic_event(UPDATE_CURRENCY, 60 * 60, RELOAD_COUNT);
}

void weather_client_get_currency(dwin_data_t *data)
{
    if ((xEventGroupGetBits(dwin_event_group) & BIT_CON_STA_OK) == 0U) {
        return;
    }
    const http_json_response_t response = read_http_json(SIMPLE_PRIVAT_API);
    if (response.status == HTTP_JSON_NO_CLIENT) {
        return;
    }
    if (response.status == HTTP_JSON_OK) {
        currency_t rates = {0};
        if (dwin_parse_currency_rates(response.body, &rates)) {
            publish_currency_rates(data, &rates);
        }
        cJSON_Delete(response.body);
    }
    dwin_timer_set_new_command(UPDATE_DATA_COMPLETE);
}
