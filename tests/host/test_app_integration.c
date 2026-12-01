#include "driver/gpio.h"
#include "driver/uart.h"
#include "dwin_drivers.h"
#include "dwin_commands.h"
#include "dwin_events.h"
#include "dwin_help.h"
#include "dwin_memory.h"
#include "dwin_services.h"
#include "dwin_timer.h"
#include "fake_nvs.h"
#include "wifi_dwin.h"

#include "freshness_utils.h"

#ifdef HOST_NETWORK_TESTS
#include "fake_http.h"
#endif

#include <assert.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdlib.h>

enum { QUEUE_CAPACITY = 8 };
typedef struct {
    size_t item_size;
    size_t count;
    unsigned int dropped;
    unsigned int resets;
    uint8_t items[QUEUE_CAPACITY][sizeof(show_queue_data_t)];
} fake_queue_t;

static fake_queue_t direct  = {.item_size = sizeof(dwin_command_t)};
static fake_queue_t service = {.item_size = 1};
static fake_queue_t display = {.item_size = sizeof(show_queue_data_t)};
static EventBits_t event_bits;
static bool mutex_locked;
static bool timer_creation_fails;
static bool timer_start_fails;
static bool timer_delete_fails;
static int critical_sections;
static int64_t now_us = 123456789;
static unsigned int frames_buzzer;
static uint8_t last_picture_written;
static unsigned int rtc_requests;
static unsigned int rtc_waits;
static unsigned int rtc_reply_on_attempt;
static unsigned int renders;
static int32_t rendered_command;
static uint8_t rendered_value;
static currency_t rendered_rates;
static uint8_t received_touch_symbol;
static jmp_buf task_exit;
static void (*on_empty)(void);
static dwin_data_t device;

char *send_buf;
EventGroupHandle_t dwin_event_group  = &event_bits;
QueueHandle_t direct_queue           = &direct;
QueueHandle_t service_queue          = &service;
QueueHandle_t show_queue             = &display;
static bool data_mutex_locked;
static unsigned int data_mutex_acquires;
SemaphoreHandle_t dwin_display_mutex = &mutex_locked;
SemaphoreHandle_t dwin_data_mutex = &data_mutex_locked;
static struct host_timer {
    esp_timer_create_args_t args;
    bool active;
} timer;

int
xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    assert(critical_sections == 0);
    fake_queue_t *target = queue;
    if (target == &display || target == &service) {
        assert(timeout == 0);
    }
    if (target->count == QUEUE_CAPACITY) {
        target->dropped++;
        return pdFALSE;
    }
    memcpy(target->items[target->count++], item, target->item_size);
    return pdTRUE;
}

int
xQueueReceive(QueueHandle_t queue, void *item, TickType_t timeout)
{
    assert(timeout == portMAX_DELAY);
    fake_queue_t *target = queue;
    if (target->count == 0 && on_empty != NULL) {
        on_empty();
    }
    if (target->count == 0) {
        assert(!mutex_locked);
        longjmp(task_exit, 1);
    }
    memcpy(item, target->items[0], target->item_size);
    target->count--;
    memmove(target->items, target->items + 1, target->count * sizeof(target->items[0]));
    return pdTRUE;
}

int
xQueueReset(QueueHandle_t queue)
{
    fake_queue_t *target = queue;
    assert(target == &display && mutex_locked);
    target->count = 0;
    target->resets++;
    return pdTRUE;
}

static pthread_mutex_t fake_timer_lifecycle = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local bool timer_lifecycle_locked;

SemaphoreHandle_t
xSemaphoreCreateMutex(void)
{
    return &fake_timer_lifecycle;
}

int
xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    if (semaphore == &fake_timer_lifecycle) {
        assert(!timer_lifecycle_locked && timeout == portMAX_DELAY);
        assert(pthread_mutex_lock(&fake_timer_lifecycle) == 0);
        timer_lifecycle_locked = true;
        return pdTRUE;
    }
    bool *state = (bool *)semaphore;
    assert((state == &mutex_locked || state == &data_mutex_locked) && !(*state) &&
           timeout == portMAX_DELAY);
    *state = true;
    if (state == &data_mutex_locked) {
        data_mutex_acquires++;
    }
    return pdTRUE;
}

int
xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    if (semaphore == &fake_timer_lifecycle) {
        assert(timer_lifecycle_locked && critical_sections == 0);
        timer_lifecycle_locked = false;
        assert(pthread_mutex_unlock(&fake_timer_lifecycle) == 0);
        return pdTRUE;
    }
    bool *state = (bool *)semaphore;
    assert((state == &mutex_locked || state == &data_mutex_locked) && *state);
    *state = false;
    return pdTRUE;
}

EventBits_t
xEventGroupGetBits(EventGroupHandle_t group)
{
    assert(group == &event_bits);
    return event_bits;
}

EventBits_t
xEventGroupSetBits(EventGroupHandle_t group, EventBits_t bits)
{
    assert(group == &event_bits);
    return event_bits |= bits;
}

EventBits_t
xEventGroupClearBits(EventGroupHandle_t group, EventBits_t bits)
{
    assert(group == &event_bits);
    const EventBits_t previous = event_bits;
    event_bits &= ~bits;
    return previous;
}

EventBits_t
xEventGroupWaitBits(
    EventGroupHandle_t group, EventBits_t bits, bool clear_on_exit, bool wait_for_all, TickType_t timeout)
{
    (void)wait_for_all;
    assert(bits != BIT_PROCESS);
    if (bits == BIT_DWIN_RTC_RECEIVED) {
        assert(!mutex_locked && !data_mutex_locked && timeout == pdMS_TO_TICKS(1000));
        assert((event_bits & BIT_DWIN_RTC_RECEIVED) == 0);
        assert(++rtc_waits == rtc_requests);
        if (rtc_waits == rtc_reply_on_attempt) {
            xEventGroupSetBits(group, BIT_DWIN_RTC_RECEIVED);
        }
    }
    const EventBits_t previous = xEventGroupGetBits(group);
    if (clear_on_exit) {
        xEventGroupClearBits(group, bits);
    }
    return previous;
}

void
taskENTER_CRITICAL(portMUX_TYPE *lock)
{
    assert(lock != NULL && critical_sections == 0);
    critical_sections++;
}

void
taskEXIT_CRITICAL(portMUX_TYPE *lock)
{
    assert(lock != NULL && critical_sections == 1);
    critical_sections--;
}

void
vTaskDelay(TickType_t ticks)
{
    now_us += ticks * INT64_C(1000);
}

int64_t
esp_timer_get_time(void)
{
    return now_us;
}

esp_err_t
esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *handle)
{
    assert(timer_lifecycle_locked && critical_sections == 0);
    if (timer_creation_fails) {
        return ESP_FAIL;
    }
    assert(timer.args.callback == NULL);
    timer.args = *args;
    *handle    = &timer;
    return ESP_OK;
}

bool
esp_timer_is_active(esp_timer_handle_t handle)
{
    assert(timer_lifecycle_locked && critical_sections == 0);
    assert(handle == &timer);
    return timer.active;
}

esp_err_t
esp_timer_start_periodic(esp_timer_handle_t handle, uint64_t period)
{
    assert(timer_lifecycle_locked && critical_sections == 0);
    assert(handle == &timer && period == 1000000 && !timer.active);
    if (timer_start_fails) {
        return ESP_FAIL;
    }
    timer.active = true;
    return ESP_OK;
}

esp_err_t
esp_timer_stop(esp_timer_handle_t handle)
{
    assert(timer_lifecycle_locked && critical_sections == 0);
    assert(handle == &timer && timer.active);
    timer.active = false;
    return ESP_OK;
}

esp_err_t
esp_timer_delete(esp_timer_handle_t handle)
{
    assert(timer_lifecycle_locked && critical_sections == 0);
    assert(handle == &timer && !timer.active);
    if (timer_delete_fails) {
        return ESP_FAIL;
    }
    timer.args = (esp_timer_create_args_t){0};
    return ESP_OK;
}

const char *
esp_err_to_name(esp_err_t error)
{
    return error == ESP_ERR_TIMEOUT ? "ESP_ERR_TIMEOUT" : "fake ESP-IDF error";
}

int
gpio_get_level(int gpio)
{
    assert(gpio == DEVICE_DWIN_BUSY_GPIO);
    return !DEVICE_DWIN_BUSY_LEVEL;
}

int
uart_write_bytes(int port, const void *data, size_t size)
{
    assert(port == DEVICE_DWIN_UART_PORT);
    const uint8_t *bytes = data;
    if (size == 7U && bytes[0] == FRAME_HEADER && bytes[1] == COMMAND_SET_PIC) {
        last_picture_written = bytes[2];
    }
    if (size == 7 && bytes[0] == 0xAA && bytes[1] == 0x79) {
        assert(bytes[2] == DEVICE_BUZZER_LOUD_LEVEL);
        frames_buzzer++;
    }
    const uint8_t rtc_frame[] = {0xAA, 0x9B, 0x5A, 0xCC, 0x33, 0xC3, 0x3C};
    if (size == sizeof(rtc_frame) && memcmp(bytes, rtc_frame, size) == 0) {
        assert(mutex_locked);
        rtc_requests++;
    }
    return (int)size;
}

static void
ignore_screen(dwin_data_t *data, uint8_t command, uint8_t symbol)
{
    (void)data;
    (void)command;
    (void)symbol;
}

void
screen_handler_clock(dwin_data_t *data, uint8_t command, uint8_t symbol)
{
    ignore_screen(data, command, symbol);
    received_touch_symbol = symbol;
    if (command == KEY_INIT) {
        show_screen(UPDATE_TIME_COMPLETE, NULL, 0);
    }
}

#define STUB_SCREEN(name)                                                                                              \
    void name(dwin_data_t *data, uint8_t command, uint8_t symbol)                                                         \
    {                                                                                                                  \
        ignore_screen(data, command, symbol);                                                                          \
    }

STUB_SCREEN(screen_handler_main)
STUB_SCREEN(screen_handler_wifi_scan)
STUB_SCREEN(screen_handler_settings)
STUB_SCREEN(handle_color_settings_screen)
STUB_SCREEN(screen_handler_notifications)
STUB_SCREEN(screen_handler_ap)
STUB_SCREEN(handle_state_screen)
STUB_SCREEN(screen_handler_info)

static void
record_render(const dwin_data_t *data, int32_t command, const void *payload)
{
    assert(mutex_locked && !data_mutex_locked && data != NULL &&
           memcmp(data, &device, sizeof(dwin_data_t)) == 0);
    renders++;
    rendered_command = command;
    rendered_value   = *(const uint8_t *)payload;
    rendered_rates   = data->cur_value;
}

#define STUB_RENDER(name)                                                                                              \
    void name(const dwin_data_t *data, int32_t command, void *payload)                                                 \
    {                                                                                                                  \
        record_render(data, command, payload);                                                                         \
    }

STUB_RENDER(show_screen_main)
STUB_RENDER(show_clock_handler)
STUB_RENDER(show_screen_ssid)
STUB_RENDER(show_screen_settings)
STUB_RENDER(show_color_screen_handler)
STUB_RENDER(show_screen_notify)
STUB_RENDER(show_screen_ap)
STUB_RENDER(show_screen_state)
STUB_RENDER(show_screen_timer)
STUB_RENDER(show_info_handler)

void
set_wifi(dwin_data_t *data, uint8_t command)
{
    ignore_screen(data, command, 0);
    abort();
}

void
set_sntp(dwin_data_t *data, uint8_t command)
{
    set_wifi(data, command);
}

#ifndef HOST_NETWORK_TESTS
void
weather_client_get_weather(dwin_data_t *data, uint8_t command)
{
    set_wifi(data, command);
}

void
weather_client_get_currency(dwin_data_t *data)
{
    set_wifi(data, 0);
}
#endif

static void
drain_task(void (*task)(void *))
{
    if (setjmp(task_exit) == 0) {
        task(&device);
        abort();
    }
}

static void
enqueue_touch(uint8_t command)
{
    const dwin_command_t input = {.command = command, .symbol = 0U};
    assert(xQueueSend(direct_queue, &input, 0) == pdTRUE);
}

static void
tick(void)
{
    assert(timer.active);
    now_us += INT64_C(1000000);
    timer.args.callback(timer.args.arg);
}

static void
advance_countdown(void)
{
    static unsigned int phase;
    switch (phase++) {
    case 0:
        device.timer_data[INDEX_MIN_T] = 0;
        device.timer_data[INDEX_SEC_T] = 2;
        enqueue_touch(KEY_ENTER);
        break;
    case 1:
        tick();
        break;
    case 2:
        assert(device.timer_data[INDEX_SEC_T] == 1);
        enqueue_touch(KEY_PAUSA);
        break;
    case 3:
        tick();
        assert(direct.count == 0 && device.timer_data[INDEX_SEC_T] == 1);
        enqueue_touch(KEY_ENTER);
        break;
    case 4:
        tick();
        break;
    default:
        assert(device.timer_data[INDEX_SEC_T] == 0);
        if (device.timer_deadline_us == 0) {
            on_empty = NULL;
        } else {
            tick();
        }
        break;
    }
}

static void
test_countdown(void)
{
    enqueue_touch(TIMER_SCREEN);
    on_empty = advance_countdown;
    drain_task(task_direction);
    assert(frames_buzzer == NUMBER_SIG_BUZ);
    assert(device.timer_data[INDEX_MIN_T] == 10 && device.timer_data[INDEX_SEC_T] == 0);
    tick();
    assert(direct.count == 0);
}

static void
advance_background_timer(void)
{
    static unsigned int phase;
    switch (phase++) {
    case 0:
        device.timer_data[INDEX_MIN_T] = 0;
        device.timer_data[INDEX_SEC_T] = 2;
        enqueue_touch(KEY_ENTER);
        break;
    case 1:
        enqueue_touch(MAIN_SCREEN);
        break;
    case 2:
        assert(cur_screen_id == MAIN_SCREEN && device.timer_deadline_us > 0);
        tick();
        break;
    case 3:
        assert(device.timer_data[INDEX_SEC_T] == 1);
        enqueue_touch(TIMER_SCREEN);
        break;
    case 4:
        assert(cur_screen_id == TIMER_SCREEN && device.timer_deadline_us > 0);
        assert(device.timer_data[INDEX_SEC_T] == 1);
        enqueue_touch(MAIN_SCREEN);
        break;
    default:
        assert(cur_screen_id == MAIN_SCREEN);
        if (device.timer_deadline_us > 0) {
            tick();
        } else {
            on_empty = NULL;
        }
        break;
    }
}

static void
test_background_timer(void)
{
    enqueue_touch(TIMER_SCREEN);
    on_empty = advance_background_timer;
    drain_task(task_direction);
    assert(device.timer_deadline_us == 0 && frames_buzzer == NUMBER_SIG_BUZ);
    assert(cur_screen_id == MAIN_SCREEN);
}

static void
test_timer_duration_edit(void)
{
    cur_screen_id = TIMER_SCREEN;
    screen_handler_timer(&device, KEY_INIT, 0U);
    device.timer_data[INDEX_MIN_T] = 58;
    screen_handler_timer(&device, KEY_START_AREA + AREA_TIMER_MIN, 0U);
    assert(device.timer_data[INDEX_MIN_T] == 0);
    screen_handler_timer(&device, KEY_START_AREA + AREA_TIMER_SEC, 0U);
    device.timer_data[INDEX_SEC_T] = 12;
    screen_handler_timer(&device, KEY_START_AREA + AREA_TIMER_SEC, 0U);
    assert(device.timer_data[INDEX_SEC_T] == 20);
    screen_handler_timer(&device, 0U, '5');
    assert(device.timer_data[INDEX_SEC_T] == 5);
}

static void
test_timer_missed_ticks(void)
{
    screen_handler_timer(&device, KEY_INIT, 0);
    device.timer_data[INDEX_MIN_T] = 0;
    device.timer_data[INDEX_SEC_T] = 5;
    screen_handler_timer(&device, KEY_ENTER, 0);
    now_us += INT64_C(3000000);
    screen_handler_timer(&device, KEY_TIMER_TICK, 0);
    assert(device.timer_data[INDEX_SEC_T] == 2);
    screen_handler_timer(&device, KEY_PAUSA, 0);
    now_us += INT64_C(10000000);
    screen_handler_timer(&device, KEY_TIMER_TICK, 0);
    assert(device.timer_data[INDEX_SEC_T] == 2 && frames_buzzer == 0);
    screen_handler_timer(&device, KEY_ENTER, 0);
    now_us += INT64_C(2000000);
    screen_handler_timer(&device, KEY_TIMER_TICK, 0);
    assert(device.timer_data[INDEX_SEC_T] == 0 && frames_buzzer == 1);
}

static void
test_full_queue(void)
{
    assert(dwin_timer_set_periodic_event(KEY_DECREMENT, 1, ONLY_ONCE) == ESP_OK);
    assert(dwin_timer_set_periodic_event(KEY_INIT, 1, RELOAD_COUNT) == ESP_OK);
    for (size_t i = 0; i < QUEUE_CAPACITY; i++) {
        enqueue_touch(KEY_PAUSA);
    }
    tick();
    assert(direct.dropped == 2 && direct.count == QUEUE_CAPACITY && !critical_sections);
    direct.count = 0;
    tick();
    assert(direct.count == 1 && direct.items[0][0] == KEY_INIT && direct.items[0][1] == 0);
}

static void
test_registration(void)
{
    assert(dwin_timer_set_periodic_event(0, 1, ONLY_ONCE) == ESP_ERR_INVALID_ARG);
    assert(dwin_timer_set_periodic_event(KEY_INIT, 0, ONLY_ONCE) == ESP_ERR_INVALID_ARG);
    timer_creation_fails = true;
    assert(dwin_timer_set_periodic_event(KEY_INIT, 1, ONLY_ONCE) == ESP_FAIL);
    timer_creation_fails = false;
    timer_start_fails    = true;
    assert(dwin_timer_set_periodic_event(KEY_PAUSA, 1, ONLY_ONCE) == ESP_FAIL);
    timer_start_fails = false;
    assert(dwin_timer_set_periodic_event(KEY_DECREMENT, 1, ONLY_ONCE) == ESP_OK);
    assert(dwin_timer_set_periodic_event(KEY_DECREMENT, 2, ONLY_ONCE) == ESP_OK);
    tick();
    assert(direct.count == 0);
    tick();
    assert(direct.count == 1 && direct.items[0][0] == KEY_DECREMENT);
    dwin_timer_set_new_command(KEY_INIT);
    assert(direct.count == 2 && direct.items[1][0] == KEY_INIT && direct.items[1][1] == 0);
    stop_event_timer();
    remove_event_timer();
}

static pthread_barrier_t registration_start;

static void *
register_timer_command(void *arg)
{
    const uint8_t command = *(const uint8_t *)arg;
    const int ready = pthread_barrier_wait(&registration_start);
    assert(ready == 0 || ready == PTHREAD_BARRIER_SERIAL_THREAD);
    assert(dwin_timer_set_periodic_event(command, 1, ONLY_ONCE) == ESP_OK);
    return NULL;
}

static void
test_timer_parallel_registration(void)
{
    uint8_t first_command = KEY_ENTER, second_command = KEY_PAUSA;
    pthread_t first, second;
    assert(pthread_barrier_init(&registration_start, NULL, 2) == 0);
    assert(pthread_create(&first, NULL, register_timer_command, &first_command) == 0);
    assert(pthread_create(&second, NULL, register_timer_command, &second_command) == 0);
    assert(pthread_join(first, NULL) == 0 && pthread_join(second, NULL) == 0);
    assert(pthread_barrier_destroy(&registration_start) == 0);
    tick();
    assert(direct.count == 2);
    assert((direct.items[0][0] == first_command && direct.items[1][0] == second_command) ||
           (direct.items[0][0] == second_command && direct.items[1][0] == first_command));
    remove_event_timer();
}

static void
test_timer_registration_rollback(void)
{
    assert(dwin_timer_set_periodic_event(KEY_ENTER, 2, ONLY_ONCE) == ESP_OK);
    stop_event_timer();
    timer_start_fails = true;
    assert(dwin_timer_set_periodic_event(KEY_ENTER, 1, ONLY_ONCE) == ESP_FAIL);
    assert(dwin_timer_set_periodic_event(KEY_PAUSA, 1, ONLY_ONCE) == ESP_FAIL);
    timer_start_fails = false;
    assert(dwin_timer_set_periodic_event(KEY_DECREMENT, 1, ONLY_ONCE) == ESP_OK);
    tick();
    assert(direct.count == 1 && direct.items[0][0] == KEY_DECREMENT);
    tick();
    assert(direct.count == 2 && direct.items[1][0] == KEY_ENTER);
}

static void
test_timer_picture_rollback(void)
{
    cur_screen_id = TIMER_SCREEN;
    screen_handler_timer(&device, KEY_INIT, 0);
    assert(last_picture_written == TIMER_STOP_PIC);
    stop_event_timer();
    last_picture_written = TIMER_RUN_PIC;
    timer_start_fails = true;
    screen_handler_timer(&device, KEY_ENTER, 0);
    assert(device.timer_deadline_us == 0 && last_picture_written == TIMER_STOP_PIC);

    timer_start_fails = false;
    screen_handler_timer(&device, KEY_ENTER, 0);
    assert(device.timer_deadline_us > now_us && last_picture_written == TIMER_RUN_PIC);
    screen_handler_timer(&device, KEY_PAUSA, 0);
    assert(device.timer_deadline_us == 0 && last_picture_written == TIMER_STOP_PIC);
}

static void
test_timer_capacity(void)
{
    for (uint8_t command = 1; command <= 64; command++) {
        assert(dwin_timer_set_periodic_event(command, 10, ONLY_ONCE) == ESP_OK);
    }
    assert(dwin_timer_set_periodic_event(65, 1, ONLY_ONCE) == ESP_FAIL);
    assert(dwin_timer_set_periodic_event(64, 1, ONLY_ONCE) == ESP_OK);
    dwin_timer_remove_periodic_event(1);
    dwin_timer_remove_periodic_event(1);
    assert(dwin_timer_set_periodic_event(65, 1, ONLY_ONCE) == ESP_OK);
    tick();
    assert(direct.count == 2 && direct.dropped == 0);
    assert(direct.items[0][0] == 65 && direct.items[0][1] == 0);
    assert(direct.items[1][0] == 64 && direct.items[1][1] == 0);
    tick();
    assert(direct.count == 2);
}

static void
test_timer_without_queue(void)
{
    direct_queue = NULL;
    dwin_timer_set_new_command(KEY_ENTER);
    assert(dwin_timer_set_periodic_event(KEY_PAUSA, 1, ONLY_ONCE) == ESP_OK);
    assert(dwin_timer_set_periodic_event(KEY_DECREMENT, 1, RELOAD_COUNT) == ESP_OK);
    tick();
    assert(direct.count == 0);
    direct_queue = &direct;
    tick();
    assert(direct.count == 1 && direct.items[0][0] == KEY_DECREMENT);
}

static void
test_timer_lifecycle(void)
{
    stop_event_timer();
    remove_event_timer();
    assert(dwin_timer_set_periodic_event(KEY_ENTER, 1, ONLY_ONCE) == ESP_OK);
    tick();
    assert(direct.count == 1);
    timer_delete_fails = true;
    remove_event_timer();
    assert(!timer.active && timer.args.callback != NULL);
    timer_delete_fails = false;
    remove_event_timer();
    assert(!timer.active && timer.args.callback == NULL);
    remove_event_timer();

    assert(dwin_timer_set_periodic_event(KEY_PAUSA, 1, ONLY_ONCE) == ESP_OK);
    tick();
    assert(direct.count == 2 && direct.items[1][0] == KEY_PAUSA);
    stop_event_timer();
    assert(!timer.active);
    assert(dwin_timer_set_periodic_event(KEY_DECREMENT, 1, ONLY_ONCE) == ESP_OK);
    tick();
    assert(direct.count == 3 && direct.items[2][0] == KEY_DECREMENT);
    stop_event_timer();
    remove_event_timer();
}

static void
test_display(void)
{
    const uint8_t payload = 42;
    cur_screen_id         = CLOCK_SCREEN;
    cur_view_generation   = 3;
    show_screen(UPDATE_DATA_COMPLETE, &payload, sizeof(payload));
    cur_screen_id = MAIN_SCREEN;
    cur_view_generation++;
    show_screen(UPDATE_WEATHER_COMPLETE, &payload, sizeof(payload));
    cur_screen_id = CLOCK_SCREEN;
    show_screen(UPDATE_TIME_COMPLETE, &payload, sizeof(payload));
    drain_task(task_show);
    assert(renders == 1 && rendered_command == UPDATE_TIME_COMPLETE && rendered_value == payload);

    cur_screen_id = END_KEY_SCREEN_TASK;
    show_screen(UPDATE_TIME_COMPLETE, &payload, sizeof(payload));
    drain_task(task_show);
    assert(renders == 1);

    cur_screen_id = START_SCREEN_TASK - 1;
    show_screen(UPDATE_TIME_COMPLETE, &payload, sizeof(payload));
    drain_task(task_show);
    assert(renders == 1);
}

static void
test_display_transitions(void)
{
    cur_screen_id       = MAIN_SCREEN;
    cur_view_generation = 1;
    show_screen(UPDATE_WEATHER_COMPLETE, NULL, 0);
    enqueue_touch(CLOCK_SCREEN);
    enqueue_touch(MAIN_SCREEN);
    enqueue_touch(CLOCK_SCREEN);
    drain_task(task_direction);
    assert(display.resets == 3 && display.count == 1);
    assert(cur_screen_id == CLOCK_SCREEN && cur_view_generation == 4);
    drain_task(task_show);
    assert(renders == 1 && rendered_command == UPDATE_TIME_COMPLETE);
}

static void
test_touch_symbol(void)
{
    const dwin_command_t message = {.command = KEY_INCREMENT, .symbol = 0xE5U};
    enqueue_touch(CLOCK_SCREEN);
    assert(xQueueSend(direct_queue, &message, 0) == pdTRUE);
    drain_task(task_direction);
    assert(received_touch_symbol == 0xE5U);
}

static void
test_service_queue_full(void)
{
    const uint8_t existing = GET_WEATHER;
    for (size_t i = 0; i < QUEUE_CAPACITY; i++) {
        assert(xQueueSend(service_queue, &existing, 0) == pdTRUE);
    }
    enqueue_touch(REQUEST_DWIN_RTC);
    enqueue_touch(CLOCK_SCREEN);
    drain_task(task_direction);
    assert(service.dropped == 1 && service.count == QUEUE_CAPACITY);
    assert(cur_screen_id == CLOCK_SCREEN);
}

static void
test_display_queue_full(void)
{
    cur_screen_id = CLOCK_SCREEN;
    for (size_t i = 0; i < QUEUE_CAPACITY; i++) {
        show_screen(UPDATE_TIME_COMPLETE, NULL, 0);
    }
    xSemaphoreTake(dwin_display_mutex, portMAX_DELAY);
    show_screen(UPDATE_WEATHER_COMPLETE, NULL, 0);
    xSemaphoreGive(dwin_display_mutex);
    assert(display.dropped == 1 && display.count == QUEUE_CAPACITY);
    drain_task(task_show);
    assert(renders == QUEUE_CAPACITY && rendered_command == UPDATE_TIME_COMPLETE);
}

static void
test_rtc(unsigned int reply_on_attempt)
{
    event_bits = BIT_IS_TIME | BIT_DWIN_RTC_RECEIVED;
    rtc_reply_on_attempt = reply_on_attempt;
    enqueue_touch(REQUEST_DWIN_RTC);
    drain_task(task_direction);
    assert(rtc_requests == 0 && service.count == 1);
    drain_task(task_service);
    const unsigned int expected_attempts = reply_on_attempt ? reply_on_attempt : 3;
    assert(rtc_requests == expected_attempts && rtc_waits == expected_attempts);
    assert(event_bits & BIT_IS_TIME);
    assert(!mutex_locked && !data_mutex_locked);
}

static void
test_weather_picture_snapshot(void)
{
    assert(DWIN_PANEL_CACHE_MAX_AGE_US == INT64_C(10800000000));
    assert((event_bits & BIT_CON_STA_OK) == 0U);
    now_us += DWIN_PANEL_CACHE_MAX_AGE_US;
    device.weather_data.updated_at_us = now_us - DWIN_PANEL_CACHE_MAX_AGE_US;
    device.weather_data.weather_pic = WEAT_CLEAR_DAY_PIC;
    xSemaphoreTake(dwin_display_mutex, portMAX_DELAY);
    assert(dwin_help_get_panel_cache(&device).weather_picture == WEAT_CLEAR_DAY_PIC);
    now_us++;
    assert(dwin_help_get_panel_cache(&device).weather_picture == NO_WEATHER_PIC);
    device.weather_data.updated_at_us = now_us + 1;
    assert(dwin_help_get_panel_cache(&device).weather_picture == NO_WEATHER_PIC);
    xSemaphoreGive(dwin_display_mutex);
    assert(data_mutex_acquires == 3 && !data_mutex_locked);
}

static void
test_wifi_persistence(void)
{
    nvs_handle_t nvs;
    assert(nvs_open("nvs", NVS_READWRITE, &nvs) == ESP_OK);
    assert(nvs_set_str(nvs, "ssid", "stored-net") == ESP_OK);
    assert(nvs_set_str(nvs, "password", "stored-value") == ESP_OK);
    assert(nvs_set_u32(nvs, "flag", BIT_SOUNDS_ALLOW | BIT_CON_STA_OK) == ESP_OK);
    assert(nvs_commit(nvs) == ESP_OK);
    nvs_close(nvs);

    strcpy(device.ssid_name, "pending-net");
    strcpy(device.pwd_wifi, "pending-value");
    const uint8_t key = CHECK_NET_DATA;
    assert(xQueueSend(service_queue, &key, 0) == pdTRUE);
    drain_task(task_service);
    assert(strcmp(device.ssid_name, "stored-net") == 0 && strcmp(device.pwd_wifi, "stored-value") == 0);
    assert(fake_nvs_commits == 1 && fake_nvs_open_handles == 0);

    strcpy(device.ssid_name, "new-net");
    strcpy(device.pwd_wifi, "new-value");
    event_bits = BIT_CON_STA_OK;
    assert(xQueueSend(service_queue, &key, 0) == pdTRUE);
    drain_task(task_service);
    assert(fake_nvs_commits == 3 && fake_nvs_open_handles == 0);

    device     = (dwin_data_t){0};
    event_bits = 0;
    assert(xQueueSend(service_queue, &key, 0) == pdTRUE);
    drain_task(task_service);
    assert(strcmp(device.ssid_name, "new-net") == 0 && strcmp(device.pwd_wifi, "new-value") == 0);
    dwin_memory_read_all(&device);
    assert(event_bits == BIT_SOUNDS_ALLOW);
    assert(fake_nvs_open_handles == 0);

    fake_nvs_open_fails = true;
    strcpy(device.ssid_name, "unsaved");
    assert(xQueueSend(service_queue, &key, 0) == pdTRUE);
    drain_task(task_service);
    assert(strcmp(device.ssid_name, "unsaved") == 0);
    assert(fake_nvs_commits == 3 && fake_nvs_open_handles == 0);
}

static void
test_nvs_boundaries(void)
{
    nvs_handle_t handle;
    uint8_t stored_colors[COLOR_INTERFACE_NUMBER] = {1U, 2U, 3U};
    uint8_t stored_notifications[SIZE_NOTIFICATION];
    memset(stored_notifications, 23, sizeof(stored_notifications));
    char stored_api[SIZE_API + 1U];
    memset(stored_api, 'k', sizeof(stored_api) - 1U);
    stored_api[SIZE_API] = '\0';
    strcpy(device.city_name, "fallback");
    assert(nvs_open("nvs", NVS_READWRITE, &handle) == ESP_OK);
    assert(nvs_set_str(handle, "api", stored_api) == ESP_OK);
    assert(nvs_set_blob(handle, "color", stored_colors, sizeof(stored_colors)) == ESP_OK);
    assert(nvs_set_blob(handle, "notif", stored_notifications, sizeof(stored_notifications)) == ESP_OK);
    assert(nvs_set_i32(handle, "offset", -7) == ESP_OK);
    nvs_close(handle);

    dwin_memory_read_all(&device);
    assert(fake_nvs_readonly_opens == 1 && fake_nvs_open_handles == 0);
    assert(strcmp(device.buf_api, stored_api) == 0 && strcmp(device.city_name, "fallback") == 0);
    assert(memcmp(device.colors_interface, stored_colors, sizeof(stored_colors)) == 0);
    assert(memcmp(device.notif_data, stored_notifications, sizeof(stored_notifications)) == 0);
    int32_t offset = 0;
    dwin_memory_read_offset(&offset);
    assert(offset == -7);

    char oversized_api[SIZE_API + 2U];
    memset(oversized_api, 'x', sizeof(oversized_api) - 1U);
    oversized_api[SIZE_API + 1U] = '\0';
    assert(nvs_open("nvs", NVS_READWRITE, &handle) == ESP_OK);
    assert(nvs_set_str(handle, "api", oversized_api) == ESP_OK);
    assert(nvs_set_blob(handle, "color", stored_colors, sizeof(stored_colors) - 1U) == ESP_OK);
    nvs_close(handle);
    dwin_memory_read_all(&device);
    assert(strcmp(device.buf_api, stored_api) == 0);
    assert(memcmp(device.colors_interface, stored_colors, sizeof(stored_colors)) == 0);
    assert(fake_nvs_open_handles == 0);
}

static void
test_agenda_persistence(void)
{
    const char entries[] = "2026-11-30 18:30 | Dinner\n2026-12-01 09:15 | Appointment";
    assert(dwin_memory_save_agenda(entries) == ESP_OK);
    dwin_memory_read_all(&device);
    assert(strcmp(device.agenda_text, entries) == 0);
    assert(fake_nvs_commits == 1 && fake_nvs_open_handles == 0);

    assert(dwin_memory_save_agenda("2026-11-31 18:30 | Invalid") == ESP_ERR_INVALID_ARG);
    fake_nvs_write_fails = true;
    assert(dwin_memory_save_agenda("") == ESP_FAIL);
    dwin_memory_read_all(&device);
    assert(strcmp(device.agenda_text, entries) == 0 && fake_nvs_commits == 1);

    fake_nvs_write_fails = false;
    assert(dwin_memory_save_agenda("") == ESP_OK);
    dwin_memory_read_all(&device);
    assert(device.agenda_text[0] == '\0' && fake_nvs_commits == 2);
}

static void
test_nvs_clear_credential(void)
{
    dwin_data_t initial = {0};
    strcpy(initial.pwd_wifi, "saved-password");
    strcpy(initial.buf_api, "saved-key");
    dwin_memory_write(&initial, DATA_PWD);
    dwin_memory_write(&initial, DATA_API);

    assert(dwin_memory_clear_credential(DATA_CITY) == ESP_ERR_INVALID_ARG);
    fake_nvs_write_fails = true;
    assert(dwin_memory_clear_credential(DATA_PWD) == ESP_FAIL);
    dwin_data_t reloaded = {0};
    dwin_memory_read_all(&reloaded);
    assert(strcmp(reloaded.pwd_wifi, initial.pwd_wifi) == 0);
    assert(fake_nvs_commits == 2 && fake_nvs_open_handles == 0);

    fake_nvs_write_fails = false;
    assert(dwin_memory_clear_credential(DATA_PWD) == ESP_OK);
    dwin_memory_read_all(&reloaded);
    assert(reloaded.pwd_wifi[0] == '\0');
    assert(strcmp(reloaded.buf_api, initial.buf_api) == 0);

    assert(dwin_memory_clear_credential(DATA_API) == ESP_OK);
    dwin_memory_read_all(&reloaded);
    assert(reloaded.buf_api[0] == '\0');
    assert(fake_nvs_commits == 4 && fake_nvs_open_handles == 0);
}

static void
test_nvs_write_failure(void)
{
    memset(device.pwd_wifi, 'x', sizeof(device.pwd_wifi));
    dwin_memory_write(&device, DATA_PWD);
    assert(fake_nvs_commits == 0 && fake_nvs_open_handles == 0);

    fake_nvs_write_fails = true;
    strcpy(device.pwd_wifi, "valid-value");
    dwin_memory_write(&device, DATA_PWD);
    dwin_memory_write_offset(-7);
    assert(fake_nvs_commits == 0 && fake_nvs_open_handles == 0);

    int32_t offset = 42;
    dwin_memory_read_offset(&offset);
    assert(offset == 0);
    fake_nvs_write_fails = false;
    fake_nvs_commit_fails = true;
    dwin_memory_write(&device, DATA_PWD);
    assert(fake_nvs_commits == 1 && fake_nvs_open_handles == 0);

    fake_nvs_commit_fails = false;
    event_bits = BIT_SOUNDS_ALLOW | BIT_CON_STA_OK;
    dwin_memory_write(NULL, DATA_FLAGS);
    event_bits = 0;
    dwin_memory_read(NULL, DATA_FLAGS);
    assert(fake_nvs_commits == 2 && fake_nvs_open_handles == 0);
    assert(event_bits == BIT_SOUNDS_ALLOW);
}

#ifdef HOST_NETWORK_TESTS
static void
render_during_currency_download(void)
{
    assert(!data_mutex_locked && !mutex_locked);
    drain_task(task_show);
}

static void
test_currency_publication(void)
{
    event_bits = BIT_CON_STA_OK | BIT_IS_TIME;
    fake_http_response =
        "[{\"ccy\":\"USD\",\"buy\":\"41.20\",\"sale\":\"41.80\"},"
        "{\"ccy\":\"EUR\",\"buy\":\"47.50\",\"sale\":\"48.00\"}]";
    weather_client_get_currency(&device);
    const currency_t initial = device.cur_value;
    assert(initial.updated_at_us == now_us);
    assert(initial.usd_bay == 41.20f && initial.eur_sale == 48.0f);
    assert(initial.usd_state == NO_CHANGE && initial.eur_state == NO_CHANGE);
    const unsigned int initial_acquires = data_mutex_acquires;

    now_us += INT64_C(1000000);
    fake_http_response = "[{\"ccy\":\"USD\",\"buy\":\"40.00\",\"sale\":\"42.00\"}]";
    weather_client_get_currency(&device);
    assert(device.cur_value.updated_at_us == initial.updated_at_us);
    assert(device.cur_value.usd_sale == initial.usd_sale && device.cur_value.eur_bay == initial.eur_bay);
    assert(data_mutex_acquires == initial_acquires);

    fake_http_result = ESP_ERR_TIMEOUT;
    weather_client_get_currency(&device);
    assert(device.cur_value.updated_at_us == initial.updated_at_us);
    assert(data_mutex_acquires == initial_acquires);

    fake_http_result = ESP_OK;
    fake_http_response =
        "[{\"ccy\":\"USD\",\"buy\":\"41.30\",\"sale\":\"42.00\"},"
        "{\"ccy\":\"EUR\",\"buy\":\"47.20\",\"sale\":\"47.80\"}]";
    fake_http_status = 503;
    weather_client_get_currency(&device);
    assert(device.cur_value.updated_at_us == initial.updated_at_us);
    assert(data_mutex_acquires == initial_acquires);

    fake_http_status = 200;
    const uint8_t payload = 7;
    cur_screen_id = MAIN_SCREEN;
    show_screen(UPDATE_DATA_COMPLETE, &payload, sizeof(payload));
    fake_http_between_chunks = render_during_currency_download;
    weather_client_get_currency(&device);
    fake_http_between_chunks = NULL;

    assert(renders == 1 && rendered_value == payload);
    assert(rendered_rates.updated_at_us == initial.updated_at_us);
    assert(rendered_rates.usd_sale == initial.usd_sale && rendered_rates.eur_sale == initial.eur_sale);
    assert(device.cur_value.updated_at_us == now_us);
    assert(device.cur_value.usd_bay == 41.30f && device.cur_value.eur_sale == 47.80f);
    assert(device.cur_value.usd_state == GO_UP && device.cur_value.eur_state == GO_DOWN);
    assert(data_mutex_acquires == initial_acquires + 2U && !data_mutex_locked && !mutex_locked);
    assert(fake_http_cleanups == 5U);
}

static const char *
paired_network_response(const char *url)
{
    if (strcmp(url, SIMPLE_PRIVAT_API) == 0) {
        assert(device.weather_data.updated_at_us == now_us);
        assert(device.cur_value.updated_at_us != now_us);
        assert(!data_mutex_locked);
        return "[{\"ccy\":\"USD\",\"buy\":\"41.10\",\"sale\":\"41.20\"},"
               "{\"ccy\":\"EUR\",\"buy\":\"47.10\",\"sale\":\"47.20\"}]";
    }
    assert(strstr(url, "Kyiv") != NULL);
    return "{\"list\":[{\"weather\":[{\"id\":800}],\"main\":{\"temp\":5}}]}";
}

static void
test_weather_rates_queue(void)
{
    const uint8_t weather = GET_WEATHER;
    const uint8_t rates = UPDATE_CURRENCY;
    const uint8_t payload = 5;
    memset(device.buf_api, 'x', SIZE_API);
    strcpy(device.city_name, "Kyiv");
    event_bits = BIT_CON_STA_OK;
    cur_screen_id = MAIN_SCREEN;
    for (size_t i = 0; i < QUEUE_CAPACITY; i++) {
        show_screen(UPDATE_DATA_COMPLETE, &payload, sizeof(payload));
    }
    show_screen(UPDATE_DATA_COMPLETE, &payload, sizeof(payload));
    assert(display.dropped == 1U);
    fake_http_response_for_url = paired_network_response;
    assert(xQueueSend(service_queue, &weather, 0) == pdTRUE);
    assert(xQueueSend(service_queue, &rates, 0) == pdTRUE);
    drain_task(task_service);
    fake_http_response_for_url = NULL;
    assert(device.weather_data.updated_at_us == now_us);
    assert(device.cur_value.updated_at_us == now_us);
    assert(fake_http_cleanups == 2U && service.count == 0U);
    assert(direct.count == 2U && direct.items[0][0] == UPDATE_WEATHER_COMPLETE);
    assert(direct.items[1][0] == UPDATE_DATA_COMPLETE);
    drain_task(task_show);
    assert(renders == QUEUE_CAPACITY && rendered_value == payload);
    assert(rendered_rates.eur_sale == 47.20f && rendered_rates.usd_bay == 41.10f);
    assert(!data_mutex_locked && !mutex_locked);
}

static void
test_weather_reconnect(void)
{
    memset(device.buf_api, 'x', SIZE_API);
    strcpy(device.city_name, "Kyiv");
    fake_http_response = "{\"list\":[{\"main\":{\"temp\":5}}]}";
    event_bits = BIT_WEATHER_OK;
    const int64_t cached_at = now_us - INT64_C(60000000);
    device.weather_data.updated_at_us = cached_at;
    device.weather_data.weather_pic = WEAT_CLEAR_DAY_PIC;
    const uint8_t weather = GET_WEATHER;
    const uint8_t rtc = REQUEST_DWIN_RTC;
    assert(xQueueSend(service_queue, &weather, 0) == pdTRUE);
    assert(xQueueSend(service_queue, &weather, 0) == pdTRUE);
    assert(xQueueSend(service_queue, &rtc, 0) == pdTRUE);
    drain_task(task_service);
    assert(event_bits & BIT_WEATHER_PENDING);
    assert(fake_http_cleanups == 0 && rtc_requests == 3);
    assert(device.weather_data.updated_at_us == cached_at);
    assert(dwin_help_get_panel_cache(&device).weather_picture == WEAT_CLEAR_DAY_PIC);
    assert(direct.count == 3 && direct.items[0][0] == RECONNECT_STA);
    assert(direct.items[1][0] == UPDATE_WEATHER_COMPLETE && direct.items[2][0] == UPDATE_WEATHER_COMPLETE);

    direct.count = 0;
    event_bits |= BIT_CON_STA_OK | BIT_DENIED_STA;
    assert(xQueueSend(service_queue, &weather, 0) == pdTRUE);
    drain_task(task_service);
    assert(fake_http_cleanups == 0 && direct.count == 1);
    direct.count = 0;

    event_bits &= ~BIT_DENIED_STA;
    fake_http_result = ESP_ERR_TIMEOUT;
    now_us = cached_at + DWIN_PANEL_CACHE_MAX_AGE_US + 1;
    assert(xQueueSend(service_queue, &weather, 0) == pdTRUE);
    drain_task(task_service);
    assert(device.weather_data.updated_at_us == cached_at);
    assert(dwin_help_get_panel_cache(&device).weather_picture == NO_WEATHER_PIC);
    fake_http_result = ESP_OK;
    fake_http_response = "{\"list\":[{\"weather\":[{\"id\":800}],\"main\":{\"temp\":5}}]}";
    assert(xQueueSend(service_queue, &weather, 0) == pdTRUE);
    drain_task(task_service);
    assert(fake_http_cleanups == 2 && !(event_bits & BIT_WEATHER_PENDING));
    assert(device.weather_data.outdoor == 5 && device.weather_data.updated_at_us == now_us);
    assert(dwin_help_get_panel_cache(&device).weather_picture != NO_WEATHER_PIC);
}

static void
test_weather_numeric_types(void)
{
    memset(device.buf_api, 'x', SIZE_API);
    strcpy(device.city_name, "Kyiv");
    event_bits = BIT_CON_STA_OK;
    device.weather_data.outdoor = 9.0f;
    device.weather_data.weather_pic = WEAT_CLEAR_DAY_PIC;
    device.weather_data.sunrise_hour = 7;
    device.weather_data.sunset_hour = 18;
    fake_http_response =
        "{\"city\":{\"sunrise\":9223372036854775808,\"sunset\":123.5},\"list\":["
        "{\"weather\":[{\"id\":800.5}],\"main\":{\"temp\":9,\"feels_like\":-1e300},"
        "\"pop\":1.01,\"wind\":{\"speed\":1e300}},"
        "{\"pop\":1.0},"
        "{\"pop\":-0.01}]}";
    const uint8_t key = GET_WEATHER;
    assert(xQueueSend(service_queue, &key, 0) == pdTRUE);
    drain_task(task_service);
    assert(fake_http_cleanups == 1);
    assert(device.weather_data.outdoor == 9.0f && device.weather_data.weather_pic == WEAT_CLEAR_DAY_PIC);
    assert(device.weather_data.sunrise_hour == 7 && device.weather_data.sunset_hour == 18);
    assert(device.weather_data.temp[0] == 9.0f && device.weather_data.feels_like_mask == 0U);
    assert(device.weather_data.wind_speed[0] == 0.0f);
    assert(device.weather_data.pop[0] == 0 && device.weather_data.pop[1] == 100 &&
           device.weather_data.pop[2] == 0);
}

static void
test_weather(const char *scenario)
{
    memset(device.buf_api, 'x', SIZE_API);
    strcpy(device.city_name, "Kyiv");
    event_bits                        = BIT_CON_STA_OK;
    const int64_t updated_at          = now_us - INT64_C(2000);
    device.weather_data.updated_at_us = updated_at;
    device.weather_data.outdoor       = 8;
    device.weather_data.temp[0]       = 8;
    if (strcmp(scenario, "weather_success") == 0) {
        fake_http_response =
            "{\"list\":[{\"dt\":1795978800,\"weather\":[{\"id\":800,\"description\":\"clear\"}],"
            "\"sys\":{\"pod\":\"n\"},\"main\":{\"temp\":-3.5,\"feels_like\":-6},"
            "\"pop\":0.25,\"wind\":{\"speed\":4.5}},"
            "{\"main\":{\"temp\":-2,\"feels_like\":0}},"
            "{\"main\":{\"temp\":-1}},"
            "{\"main\":{\"temp\":1,\"feels_like\":-1}},"
            "{\"main\":{\"temp\":2,\"feels_like\":1}},"
            "{\"main\":{\"temp\":3,\"feels_like\":2}},"
            "{\"main\":{\"temp\":4,\"feels_like\":3}}]}";
    } else if (strcmp(scenario, "weather_incomplete") == 0) {
        fake_http_response = "{\"message\":\"forecast missing\"}";
    } else if (strcmp(scenario, "weather_bad_json") == 0) {
        fake_http_response = "{";
    } else if (strcmp(scenario, "weather_invalid_first") == 0) {
        fake_http_response = "{\"list\":[{\"main\":{\"temp\":1e300}},{\"main\":{\"temp\":8}}]}";
    } else if (strcmp(scenario, "weather_short_timestamp") == 0) {
        fake_http_response = "{\"list\":[{\"dt\":\"x\",\"main\":{\"temp\":5}}]}";
    } else {
        assert(strcmp(scenario, "weather_timeout") == 0);
        fake_http_result = ESP_ERR_TIMEOUT;
    }

    const uint8_t key = GET_WEATHER;
    assert(xQueueSend(service_queue, &key, 0) == pdTRUE);
    drain_task(task_service);
    assert(fake_http_cleanups == 1);
    assert(direct.count == 1 && direct.items[0][0] == UPDATE_WEATHER_COMPLETE);
    if (strcmp(scenario, "weather_success") == 0) {
        assert(event_bits & BIT_WEATHER_OK);
        assert(device.weather_data.updated_at_us == now_us);
        assert(device.weather_data.weather_pic == WEAT_CLEAR_NIGHT_PIC);
        assert(device.weather_data.first_slot_epoch == INT64_C(1795978800));
        assert(strcmp(device.weather_data.description, "clear") == 0);
        assert(device.weather_data.outdoor == -3.5f && device.weather_data.temp[0] == -3.5f);
        assert(device.weather_data.forecast_count == 6U);
        assert(device.weather_data.feels_like_mask == 0x3BU);
        assert(device.weather_data.feels_like[1] == 0 && device.weather_data.feels_like[5] == 2);
        assert(device.weather_data.pop[0] == 25);
        assert(device.weather_data.wind_speed[0] == 4.5f && device.weather_data.feels_like[0] == -6.0f);
        assert(device.weather_data.temp[1] == -2 && device.weather_data.temp[5] == 3);
        assert(timestamp_is_fresh(device.weather_data.updated_at_us, now_us, 1000));
    } else if (strcmp(scenario, "weather_short_timestamp") == 0) {
        assert(event_bits & BIT_WEATHER_OK);
        assert(device.weather_data.updated_at_us == now_us);
        assert(device.weather_data.forecast_count == 1U && device.weather_data.feels_like_mask == 0U);
        assert(device.weather_data.outdoor == 5 && device.weather_data.first_slot_epoch == 0);
    } else {
        const bool malformed = strcmp(scenario, "weather_bad_json") == 0;
        assert(((event_bits & BIT_RESPONSE_400_SERVER) != 0U) == malformed);
        assert(!(event_bits & BIT_WEATHER_OK));
        assert(device.weather_data.updated_at_us == updated_at && device.weather_data.outdoor == 8);
        assert(device.weather_data.temp[0] == 8);
        assert(!timestamp_is_fresh(device.weather_data.updated_at_us, now_us, 1000));
    }
}
#endif

int
main(int argc, char **argv)
{
    assert(argc == 2);
    assert(dwin_timer_init() == ESP_OK);
    const char *scenario = argv[1];
    if (strcmp(scenario, "timer") == 0) {
        test_countdown();
    } else if (strcmp(scenario, "background_timer") == 0) {
        test_background_timer();
    } else if (strcmp(scenario, "timer_duration_edit") == 0) {
        test_timer_duration_edit();
    } else if (strcmp(scenario, "timer_missed_ticks") == 0) {
        test_timer_missed_ticks();
    } else if (strcmp(scenario, "timer_queue_full") == 0) {
        test_full_queue();
    } else if (strcmp(scenario, "timer_registration") == 0) {
        test_registration();
    } else if (strcmp(scenario, "timer_parallel_registration") == 0) {
        test_timer_parallel_registration();
    } else if (strcmp(scenario, "timer_picture_rollback") == 0) {
        test_timer_picture_rollback();
    } else if (strcmp(scenario, "timer_registration_rollback") == 0) {
        test_timer_registration_rollback();
    } else if (strcmp(scenario, "timer_capacity") == 0) {
        test_timer_capacity();
    } else if (strcmp(scenario, "timer_without_queue") == 0) {
        test_timer_without_queue();
    } else if (strcmp(scenario, "timer_lifecycle") == 0) {
        test_timer_lifecycle();
    } else if (strcmp(scenario, "display") == 0) {
        test_display();
    } else if (strcmp(scenario, "display_transitions") == 0) {
        test_display_transitions();
    } else if (strcmp(scenario, "touch_symbol") == 0) {
        test_touch_symbol();
    } else if (strcmp(scenario, "service_queue_full") == 0) {
        test_service_queue_full();
    } else if (strcmp(scenario, "display_queue_full") == 0) {
        test_display_queue_full();
    } else if (strcmp(scenario, "rtc_reply") == 0) {
        test_rtc(2);
    } else if (strcmp(scenario, "rtc_timeout") == 0) {
        test_rtc(0);
    } else if (strcmp(scenario, "weather_picture_snapshot") == 0) {
        test_weather_picture_snapshot();
    } else if (strcmp(scenario, "nvs_boundaries") == 0) {
        test_nvs_boundaries();
    } else if (strcmp(scenario, "nvs_clear_credential") == 0) {
        test_nvs_clear_credential();
    } else if (strcmp(scenario, "agenda_persistence") == 0) {
        test_agenda_persistence();
    } else if (strcmp(scenario, "nvs_write_failure") == 0) {
        test_nvs_write_failure();
    } else if (strcmp(scenario, "wifi_persistence") == 0) {
        test_wifi_persistence();
#ifdef HOST_NETWORK_TESTS
    } else if (strcmp(scenario, "weather_numeric_types") == 0) {
        test_weather_numeric_types();
    } else if (strcmp(scenario, "weather_rates_queue") == 0) {
        test_weather_rates_queue();
    } else if (strcmp(scenario, "currency_publication") == 0) {
        test_currency_publication();
    } else if (strcmp(scenario, "weather_reconnect") == 0) {
        test_weather_reconnect();
    } else if (strncmp(scenario, "weather_", 8) == 0) {
        test_weather(scenario);
#endif
    } else {
        abort();
    }
}
