#include "dashboard_utils.h"
#include "freshness_utils.h"
#include "dwin_commands.h"
#include "dwin_help.h"
#include "dwin_memory.h"
#include "show_data.h"
#include "dwin_timer.h"
#include "dwin_uart_tx.h"
#include "espnow_devices.h"
#include "screen_handlers.h"
#include "show_screen_handlers.h"

#include <assert.h>
#include <stdlib.h>

enum { FRAME_CAPACITY = 64 };
typedef struct {
    uint8_t command;
    uint8_t picture;
    uint16_t x;
    uint16_t y;
    uint16_t color;
    uint8_t font;
    char text[SIZE_SHOW_BUF];
} captured_frame_t;

static captured_frame_t frames[FRAME_CAPACITY];
static size_t frame_count;
static int64_t now_us = INT64_C(20000000000);
static const time_t wall_time = 1796140860; /* 16:01 UTC */
static EventBits_t bits = BIT_CON_STA_OK | BIT_IS_TIME;
static bool data_locked;
static show_queue_data_t queued;
static bool pending;
static unsigned int queue_resets;
static unsigned int weather_requests;
static uint16_t scan_count;
static unsigned int scan_calls;
static unsigned int wifi_starts;
static unsigned int ssid_confirmations;
static data_identification_t saved_settings[4];
static size_t saved_setting_count;

EventGroupHandle_t dwin_event_group = &bits;
SemaphoreHandle_t dwin_data_mutex = &data_locked;
QueueHandle_t show_queue = &queued;
uint8_t cur_screen_id = MAIN_SCREEN;
uint32_t cur_view_generation = 1U;

time_t __wrap_time(time_t *output)
{
    if (output != NULL) {
        *output = wall_time;
    }
    return wall_time;
}

int64_t esp_timer_get_time(void)
{
    return now_us;
}

EventBits_t xEventGroupGetBits(EventGroupHandle_t group)
{
    assert(group == &bits);
    return bits;
}

EventBits_t xEventGroupSetBits(EventGroupHandle_t group, EventBits_t value)
{
    assert(group == &bits);
    return bits |= value;
}

EventBits_t xEventGroupClearBits(EventGroupHandle_t group, EventBits_t value)
{
    assert(group == &bits);
    const EventBits_t prior = bits;
    bits &= ~value;
    return prior;
}

esp_err_t esp_wifi_stop(void) { return ESP_OK; }

esp_err_t esp_wifi_set_mode(wifi_mode_t mode)
{
    assert(mode == WIFI_MODE_STA);
    return ESP_OK;
}

esp_err_t esp_wifi_start(void)
{
    wifi_starts++;
    return ESP_OK;
}

esp_err_t esp_wifi_clear_ap_list(void) { return ESP_OK; }

esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block)
{
    assert(config == NULL && block);
    scan_calls++;
    return ESP_OK;
}

esp_err_t esp_wifi_scan_get_ap_num(uint16_t *count)
{
    *count = scan_count;
    return ESP_OK;
}

esp_err_t esp_wifi_scan_get_ap_records(uint16_t *count, wifi_ap_record_t *records)
{
    assert(*count <= MAX_SCAN_LIST_SIZE);
    for (uint16_t i = 0; i < *count; i++) {
        records[i] = (wifi_ap_record_t){.primary = 6, .rssi = -55, .authmode = WIFI_AUTH_WPA2_PSK};
        if (i == MAX_SCAN_LIST_SIZE - 1U) {
            memcpy(records[i].ssid, "01234567890123456789012345678901", sizeof(records[i].ssid));
        } else {
            snprintf((char *)records[i].ssid, sizeof(records[i].ssid), "Net%02u", (unsigned int)i);
        }
    }
    return ESP_OK;
}

const char *esp_err_to_name(esp_err_t error)
{
    (void)error;
    return "fake error";
}

void dwin_memory_write(const dwin_data_t *device, data_identification_t key)
{
    assert(device != NULL && saved_setting_count < sizeof(saved_settings) / sizeof(saved_settings[0]));
    saved_settings[saved_setting_count++] = key;
}

void show_data_send_in_frame(uint8_t row, uint8_t column, uint8_t font, uint16_t color,
                             const char *message)
{
    assert(row == 2U && column == 3U && font == 3U && color == LEMON);
    assert(strcmp(message, "The SSID has been set") == 0);
    ssid_confirmations++;
}

int xSemaphoreTake(SemaphoreHandle_t handle, TickType_t timeout)
{
    assert(handle == &data_locked && !data_locked && timeout == portMAX_DELAY);
    data_locked = true;
    return pdTRUE;
}

int xSemaphoreGive(SemaphoreHandle_t handle)
{
    assert(handle == &data_locked && data_locked);
    data_locked = false;
    return pdTRUE;
}

void vTaskDelay(TickType_t ticks)
{
    assert(ticks == DELAY_CHANGE_PIC || ticks == DELAY_SHOW_MESSAGE);
}

int xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    assert(queue == &queued && timeout == 0 && !pending && !data_locked);
    queued = *(const show_queue_data_t *)item;
    pending = true;
    return pdTRUE;
}

int xQueueReset(QueueHandle_t queue)
{
    assert(queue == &queued);
    pending = false;
    queue_resets++;
    return pdTRUE;
}

esp_err_t dwin_timer_set_periodic_event(uint8_t command, size_t sec, int mode)
{
    (void)command;
    (void)sec;
    (void)mode;
    return ESP_OK;
}

void dwin_timer_remove_periodic_event(uint8_t command)
{
    (void)command;
}

void dwin_timer_set_new_command(uint8_t command)
{
    assert(command == GET_WEATHER);
    weather_requests++;
}

size_t dwin_services_weather_retry_delay_sec(void)
{
    return 30U;
}

bool espnow_room_sensor_snapshot(room_sensor_sample_t *sample)
{
    (void)sample;
    return false;
}

int dwin_uart_write(const void *data, size_t size)
{
    static const uint8_t footer[] = {FRAME_END};
    const uint8_t *bytes = data;
    assert(size >= 2 + sizeof(footer) && bytes[0] == FRAME_HEADER);
    assert(memcmp(bytes + size - sizeof(footer), footer, sizeof(footer)) == 0);
    assert(frame_count < FRAME_CAPACITY && !data_locked);
    captured_frame_t *frame = &frames[frame_count++];
    *frame = (captured_frame_t){.command = bytes[1]};
    if (bytes[1] == COMMAND_SET_PIC) {
        frame->picture = bytes[2];
    } else if (bytes[1] == COMMAND_PRINT) {
        const size_t header = 13;
        assert(size >= header + sizeof(footer));
        const size_t text_length = size - header - sizeof(footer);
        assert(text_length < sizeof(frame->text));
        frame->font = bytes[8];
        frame->color = (uint16_t)((bytes[9] << 8) | bytes[10]);
        frame->x = (uint16_t)((bytes[2] << 8) | bytes[3]);
        frame->y = (uint16_t)((bytes[4] << 8) | bytes[5]);
        memcpy(frame->text, bytes + header, text_length);
    }
    return (int)size;
}

static bool contains_text(uint16_t x, uint16_t y, const char *value)
{
    for (size_t i = 0; i < frame_count; i++) {
        if (frames[i].command == COMMAND_PRINT && frames[i].x == x && frames[i].y == y &&
            strncmp(frames[i].text, value, strlen(value)) == 0) {
            return true;
        }
    }
    return false;
}

static void render_queued(const dwin_data_t *device)
{
    assert(pending && queued.view_generation == cur_view_generation);
    pending = false;
    struct tm clock;
    memcpy(&clock, queued.data, sizeof(clock));
    show_screen_main(device, queued.command, &clock);
}

static void render(dwin_data_t *device, uint8_t command)
{
    frame_count = 0U;
    screen_handler_main(device, command, 0U);
    render_queued(device);
}

static void expect_repaint(uint8_t picture)
{
    assert(frames[0].command == COMMAND_CLEAR_SCREEN);
    assert(frames[1].command == COMMAND_SET_PIC && frames[1].picture == picture);
    assert(frames[2].command == COMMAND_PRINT);
}

static void initialize_weather(dwin_data_t *device, int64_t updated)
{
    static const weather_data_t forecast = {
        .weather_pic = WEAT_CLEAR_DAY_PIC,
        .forecast_count = 6,
        .first_slot_epoch = 1796148000,
        .outdoor = 4.0f,
        .pop = {75},
        .feels_like_mask = 1U,
    };
    device->weather_data = forecast;
    device->weather_data.updated_at_us = updated;
}

static void test_lifetime(void)
{
    dwin_data_t device = {0};
    initialize_weather(&device, now_us);
    device.cur_value = (currency_t){
        .updated_at_us = now_us - INT64_C(60000000),
        .usd_bay = 41.25f,
        .usd_sale = 41.80f,
        .eur_bay = 47.60f,
        .eur_sale = 48.05f,
    };
    render(&device, KEY_INIT);
    assert(contains_text(76, 16, "+4.0 C"));
    assert(contains_text(20, 92, "Rain 75% at 18:00"));
    assert(contains_text(211, 16, "41.25/41.80"));
    assert(!contains_text(16, 23, "Weather") && !contains_text(225, 23, "Rates"));
    frame_count = 0U;
    screen_handler_main(&device, KEY_MENU_SCREEN, 0U);
    assert(!pending && frame_count == 2U && frames[0].command == COMMAND_CLEAR_SCREEN);
    assert(frames[1].command == COMMAND_SET_PIC && frames[1].picture == MENU_PIC);
    screen_handler_main(&device, KEY_TIMER_TICK, 0U);
    assert(!pending && frame_count == 2U);
    render(&device, KEY_MENU_SCREEN);
    expect_repaint(WEAT_CLEAR_DAY_PIC);
    assert(contains_text(211, 16, "41.25/41.80"));


    bits &= ~BIT_CON_STA_OK;
    now_us += DWIN_PANEL_CACHE_MAX_AGE_US - INT64_C(60000000);
    render(&device, UPDATE_TIME_COMPLETE);
    assert(contains_text(76, 16, "+4.0 C") && contains_text(211, 16, "41.25/41.80"));

    now_us++;
    screen_handler_main(&device, UPDATE_TIME_COMPLETE, 0U);
    const uint32_t old_generation = queued.view_generation;
    const unsigned int old_resets = queue_resets;
    frame_count = 0U;
    screen_handler_main(&device, KEY_DETAILS_SCREEN, 0U);
    assert(queue_resets == old_resets + 1U && cur_view_generation != old_generation);
    render_queued(&device);
    expect_repaint(DETAILS_PIC);
    assert(contains_text(16, 23, "WX offline: 2h"));
    assert(contains_text(225, 23, "Rates: 3h expired"));
    assert(contains_text(79, 144, "+0.0") && contains_text(144, 144, "--"));
    assert(contains_text(404, 64, "09:00"));
    assert(!contains_text(211, 16, "41.25/41.80"));

    render(&device, KEY_DETAILS_SCREEN);
    assert(contains_text(211, 16, " -- / -- ") && contains_text(76, 16, "+4.0 C"));
    now_us = device.weather_data.updated_at_us + DWIN_PANEL_CACHE_MAX_AGE_US;
    bits |= BIT_CON_STA_OK;
    render(&device, UPDATE_TIME_COMPLETE);
    assert(contains_text(76, 16, "+4.0 C") && contains_text(211, 16, " -- / -- "));

    now_us++;
    render(&device, UPDATE_TIME_COMPLETE);
    expect_repaint(NO_WEATHER_PIC);
    assert(contains_text(20, 92, "No forecast"));
    render(&device, KEY_DETAILS_SCREEN);
    assert(weather_requests == 1U);
    assert(contains_text(87, 64, "No current forecast"));
    assert(contains_text(16, 23, "Weather: 3h expired"));

    initialize_weather(&device, now_us);
    render(&device, UPDATE_WEATHER_COMPLETE);
    expect_repaint(DETAILS_PIC);
    assert(contains_text(79, 64, "18:00"));
    render(&device, KEY_DETAILS_SCREEN);
    assert(contains_text(76, 16, "+4.0 C") && contains_text(211, 16, " -- / -- "));
    device.cur_value.updated_at_us = now_us;
    render(&device, UPDATE_DATA_COMPLETE);
    expect_repaint(WEAT_CLEAR_DAY_PIC);
    assert(contains_text(211, 16, "41.25/41.80"));
    now_us += INT64_C(60000000);
    device.cur_value.updated_at_us = now_us;
    now_us = device.weather_data.updated_at_us + DWIN_PANEL_CACHE_MAX_AGE_US + 1;
    render(&device, UPDATE_TIME_COMPLETE);
    expect_repaint(NO_WEATHER_PIC);
    assert(contains_text(20, 92, "No forecast"));
    assert(contains_text(211, 16, "41.25/41.80"));
}

static void test_empty(void)
{
    dwin_data_t device = {0};
    bits &= ~BIT_CON_STA_OK;
    render(&device, KEY_INIT);
    assert(contains_text(20, 92, "No forecast"));
    render(&device, KEY_DETAILS_SCREEN);
    assert(contains_text(16, 23, "WX offline: no data"));
    assert(contains_text(225, 23, "Rates: no data"));
    assert(contains_text(87, 64, "No current forecast"));
}

static void render_scan(dwin_data_t *device, uint8_t command)
{
    frame_count = 0U;
    screen_handler_wifi_scan(device, command, 0U);
    assert(pending && queued.screen_id == SEARCH_SSID_SCREEN);
    assert(queued.command == UPDATE_DATA_COMPLETE && queued.view_generation == cur_view_generation);
    pending = false;
    show_screen_ssid(device, queued.command, queued.data);
}

static void test_wifi_scan(void)
{
    dwin_data_t device = {0};
    cur_screen_id = SEARCH_SSID_SCREEN;
    render_scan(&device, KEY_INIT);
    assert(scan_calls == 1U && wifi_starts == 1U);
    assert(contains_text(20, 74, "No WiFi network found"));

    scan_count = 1U;
    render_scan(&device, KEY_SYNC);
    assert(scan_calls == 2U && wifi_starts == 1U);
    assert(contains_text(14, 65, " 1 Net00"));

    scan_count = 9U;
    render_scan(&device, KEY_SYNC);
    assert(contains_text(14, 209, " 9 Net08"));
    screen_handler_wifi_scan(&device, KEY_NEXT, 0U);
    assert(!pending);

    scan_count = 10U;
    render_scan(&device, KEY_SYNC);
    render_scan(&device, KEY_NEXT);
    assert(contains_text(14, 65, "10 Net09"));
    assert(!contains_text(14, 83, "11"));
    screen_handler_wifi_scan(&device, KEY_START_AREA + 1U, 0U);
    assert(!pending && ssid_confirmations == 0U && device.ssid_name[0] == 0);
    render_scan(&device, KEY_START_AREA);
    assert(ssid_confirmations == 0U);
    render_scan(&device, KEY_START_AREA);
    assert(ssid_confirmations == 1U && strcmp(device.ssid_name, "Net09") == 0);

    scan_count = 18U;
    render_scan(&device, KEY_SYNC);
    render_scan(&device, KEY_NEXT);
    assert(contains_text(14, 209, "18 01234567890123456789012345678901"));
    assert(scan_calls == 5U && wifi_starts == 1U && !data_locked);
}

static void test_ap_render(void)
{
    dwin_data_t device = {0};
    const uint8_t mac[] = {3, 4, 5, 6, 7, 8};
    show_screen_for(SERVER_SCREEN, STATION_JOINE, mac, sizeof(mac));
    assert(!pending);

    cur_screen_id = SERVER_SCREEN;
    show_screen(UPDATE_DATA_COMPLETE, NULL, 0);
    assert(pending && queued.screen_id == SERVER_SCREEN);
    show_screen_ap(&device, queued.command, queued.data);
    assert(contains_text(26, 168, "Waiting for client"));
    pending = false;
    frame_count = 0U;

    show_screen_for(SERVER_SCREEN, STATION_JOINE, mac, sizeof(mac));
    assert(pending && queued.command == STATION_JOINE);
    show_screen_ap(&device, queued.command, queued.data);
    assert(contains_text(26, 168, "Connected: 03:04:05:06:07:08"));
    pending = false;
    frame_count = 0U;

    show_screen_for(SERVER_SCREEN, STATION_LEAVE, mac, sizeof(mac));
    assert(pending && queued.command == STATION_LEAVE);
    show_screen_ap(&device, queued.command, queued.data);
    assert(contains_text(26, 168, "Disconnected: 03:04:05:06:07:08"));
    for (size_t i = 0; i < frame_count; i++) {
        if (frames[i].command == COMMAND_PRINT) {
            assert(frames[i].x + strlen(frames[i].text) * frames[i].font * 8U <= 468U);
        }
    }
}

static void test_settings_render(void)
{
    dwin_data_t device = {0};
    cur_screen_id = SETTING_SCREEN;
    screen_handler_settings(&device, KEY_INIT, 0);
    pending = false;
    screen_handler_settings(&device, 0, 'A');
    pending = false;
    screen_handler_settings(&device, 0, ' ');
    pending = false;
    screen_handler_settings(&device, 0, 'B');
    assert(strcmp(device.ssid_name, "A B") == 0);
    pending = false;
    screen_handler_settings(&device, KEY_START_AREA + AREA_PASSWORD, 0);
    pending = false;
    screen_handler_settings(&device, 0, ' ');
    assert(strcmp(device.pwd_wifi, " ") == 0);

    frame_count = 0U;
    bits |= BIT_WRONG_API_KEY;
    show_screen_settings(&device, UPDATE_DATA_COMPLETE, NULL);
    const captured_frame_t *password = NULL;
    const captured_frame_t *api = NULL;
    for (size_t i = 0; i < frame_count; i++) {
        if (frames[i].y == 93) password = &frames[i];
        if (frames[i].y == 139) api = &frames[i];
    }
    assert(password != NULL && password->color != RED);
    assert(api != NULL && api->color == RED);
    pending = false;
    screen_handler_settings(&device, KEY_SETTING_SCREEN_UP, 0);
    pending = false;
    frame_count = 0U;
    screen_handler_settings(&device, UPDATE_WEATHER_COMPLETE, 0);
    assert(frames[0].command == COMMAND_SET_PIC && frames[0].picture == SETTING_UP_LETTER_PIC);
    pending = false;
    screen_handler_settings(&device, KEY_ENTER, 0);
    assert(saved_setting_count == 0U);
    pending = false;
    screen_handler_settings(&device, KEY_CLOSE, 0);
    assert(!pending && saved_setting_count == 4U);
    assert(saved_settings[0] == DATA_API && saved_settings[1] == DATA_CITY);
    assert(saved_settings[2] == DATA_PWD && saved_settings[3] == DATA_SSID);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(setenv("TZ", "UTC0", 1) == 0);
    tzset();
    if (strcmp(argv[1], "empty") == 0) {
        test_empty();
    } else if (strcmp(argv[1], "wifi_scan") == 0) {
        test_wifi_scan();
    } else if (strcmp(argv[1], "ap") == 0) {
        test_ap_render();
    } else if (strcmp(argv[1], "settings") == 0) {
        test_settings_render();
    } else {
        assert(strcmp(argv[1], "lifetime") == 0);
        test_lifetime();
    }
    return 0;
}
