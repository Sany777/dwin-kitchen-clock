#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "dwin_drivers.h"
#include "dwin_help.h"
#include "dwin_timer.h"
#include "notification_utils.h"

static uint8_t uart_bytes[SIZE_SHOW_BUF + 32U];
static size_t uart_writes;
static size_t uart_length;
static bool uart_write_fails;
static show_queue_data_t queued_item;
static unsigned int queue_sends;
static const int64_t fake_time_us = INT64_C(123456789);
static bool fake_busy_active;
static bool allow_delay;
static TickType_t fake_ticks;
static unsigned int delay_calls;

/* Required by other entry points in the linked production files. */
char *send_buf;
EventGroupHandle_t dwin_event_group;
SemaphoreHandle_t dwin_display_mutex, dwin_data_mutex;

int
xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    (void)semaphore;
    (void)timeout;
    abort();
}

int
xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    (void)semaphore;
    abort();
}

QueueHandle_t show_queue = &queued_item;
uint8_t cur_screen_id;
uint32_t cur_view_generation;

int
uart_write_bytes(int port, const void *data, size_t size)
{
    assert(port == DEVICE_DWIN_UART_PORT);
    uart_writes++;
    if (uart_write_fails) {
        return -1;
    }
    assert(size <= sizeof(uart_bytes) - uart_length);
    memcpy(uart_bytes + uart_length, data, size);
    uart_length += size;
    return (int)size;
}

int
gpio_get_level(int gpio)
{
    assert(gpio == DEVICE_DWIN_BUSY_GPIO);
    return fake_busy_active ? DEVICE_DWIN_BUSY_LEVEL : !DEVICE_DWIN_BUSY_LEVEL;
}

TickType_t
xTaskGetTickCount(void)
{
    return fake_ticks;
}

void
vTaskDelay(TickType_t ticks)
{
    if (!allow_delay) {
        abort();
    }
    fake_ticks += ticks;
    delay_calls++;
}

EventBits_t
xEventGroupGetBits(EventGroupHandle_t group)
{
    (void)group;
    abort();
}

EventBits_t
xEventGroupSetBits(EventGroupHandle_t group, EventBits_t bits)
{
    (void)group;
    (void)bits;
    abort();
}

EventBits_t
xEventGroupClearBits(EventGroupHandle_t group, EventBits_t bits)
{
    (void)group;
    (void)bits;
    abort();
}

EventBits_t
xEventGroupWaitBits(
    EventGroupHandle_t group, EventBits_t bits, bool clear_on_exit, bool wait_for_all, TickType_t timeout)
{
    (void)group;
    (void)bits;
    (void)clear_on_exit;
    (void)wait_for_all;
    (void)timeout;
    abort();
}

int
xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    assert(queue == show_queue);
    assert(timeout == 0);
    memcpy(&queued_item, item, sizeof(queued_item));
    queue_sends++;
    return 1;
}

int64_t
esp_timer_get_time(void)
{
    return fake_time_us;
}

void
dwin_timer_set_new_command(uint8_t command)
{
    (void)command;
    abort();
}

static void
expect_buzzer_frame(uint8_t level)
{
    const uint8_t expected[] = {0xAA, 0x79, level, 0xCC, 0x33, 0xC3, 0x3C};
    assert(uart_length == sizeof(expected));
    assert(memcmp(uart_bytes, expected, sizeof(expected)) == 0);
}

static dwin_data_t
schedule_with_second_day_alarm(uint8_t hour, uint8_t minute)
{
    dwin_data_t data = {0};
    for (size_t offset = 0; offset < sizeof(data.notif_data); offset += 2) {
        data.notif_data[offset] = 100;
    }
    data.notif_data[2 * NOTIF_PER_DAY]     = hour;
    data.notif_data[2 * NOTIF_PER_DAY + 1] = minute;
    return data;
}

static void
expect_schedule_time(const dwin_data_t *data, const char *time)
{
    char output[SIZE_WEEK * NOTIF_PER_DAY * 4 + 1];
    assert(format_notification_schedule(data->notif_data, sizeof(data->notif_data), SIZE_WEEK, NOTIF_PER_DAY, output,
                                        sizeof(output)));
    assert(strlen(output) == sizeof(output) - 1);
    assert(memcmp(output, "0000", 4) == 0);
    assert(memcmp(output + 4, time, 4) == 0);
}

static void
test_notification(const char *scenario)
{
    struct tm now = {.tm_wday = 1, .tm_hour = 9, .tm_min = 15};

    if (strcmp(scenario, "active") == 0) {
        const dwin_data_t data = schedule_with_second_day_alarm(9, 15);
        expect_schedule_time(&data, "0915");
        assert(notification_alarm(&data, &now, true));
        expect_buzzer_frame(DEVICE_BUZZER_LOUD_LEVEL);
    } else if (strcmp(scenario, "disabled") == 0) {
        const dwin_data_t data = schedule_with_second_day_alarm(109, 15);
        expect_schedule_time(&data, "0915");
        assert(!notification_alarm(&data, &now, true));
        assert(uart_length == 0);
    } else if (strcmp(scenario, "muted") == 0) {
        const dwin_data_t data = schedule_with_second_day_alarm(9, 15);
        assert(notification_alarm(&data, &now, false));
        assert(uart_length == 0);
    } else if (strcmp(scenario, "overnight") == 0) {
        now.tm_hour            = 5;
        const dwin_data_t data = schedule_with_second_day_alarm(5, 15);
        assert(notification_alarm(&data, &now, true));
        assert(uart_length == 0);
    } else if (strcmp(scenario, "hourly") == 0) {
        now.tm_min             = 0;
        const dwin_data_t data = schedule_with_second_day_alarm(109, 15);
        assert(!notification_alarm(&data, &now, true));
        expect_buzzer_frame(DEVICE_BUZZER_NORMAL_LEVEL);
    } else if (strcmp(scenario, "hour_boundary") == 0) {
        const dwin_data_t data = schedule_with_second_day_alarm(10, 0);
        now.tm_min             = 55;
        assert(!notification_alarm(&data, &now, true));
        now.tm_min = 56;
        assert(notification_alarm(&data, &now, true));
        assert(uart_length == 0);
    } else if (strcmp(scenario, "quiet_boundary") == 0) {
        const dwin_data_t data = schedule_with_second_day_alarm(6, 0);
        now.tm_hour            = 5;
        now.tm_min             = 0;
        assert(!notification_alarm(&data, &now, true));
        assert(uart_length == 0);
        now.tm_hour = 6;
        assert(notification_alarm(&data, &now, true));
        expect_buzzer_frame(DEVICE_BUZZER_LOUD_LEVEL);
    } else {
        abort();
    }
}

static void
test_show_queue(const char *scenario)
{
    uint8_t payload[sizeof(queued_item.data) + 1];
    uint8_t expected[sizeof(queued_item.data)] = {0};
    memset(payload, 0xA5, sizeof(payload));
    cur_screen_id         = CLOCK_SCREEN;
    cur_view_generation   = 42;
    const int32_t command = UPDATE_TIME_COMPLETE;

    if (strcmp(scenario, "queue_payload") == 0) {
        memcpy(expected, payload, sizeof(expected));
        show_screen(command, payload, sizeof(expected));
        memset(payload, 0, sizeof(payload));
    } else if (strcmp(scenario, "queue_empty") == 0) {
        show_screen(command, NULL, 0);
    } else if (strcmp(scenario, "queue_oversized") == 0) {
        show_screen(command, payload, sizeof(payload));
    } else {
        abort();
    }

    assert(queue_sends == 1);
    assert(queued_item.command == command);
    assert(queued_item.screen_id == CLOCK_SCREEN);
    assert(queued_item.view_generation == 42);
    assert(queued_item.queued_at_us == fake_time_us);
    assert(memcmp(queued_item.data, expected, sizeof(expected)) == 0);
}

static void
test_time_and_brightness(void)
{
    assert(setenv("TZ", "UTC0", 1) == 0);
    tzset();
    struct tm night;
    struct tm day;
    dwin_local_time(0, &night);
    dwin_local_time(4 * 86400 + 6 * 3600, &day);
    assert(night.tm_hour == 0 && night.tm_wday == 3);
    assert(day.tm_hour == 6 && day.tm_wday == 0);
    assert(uart_length == 0);

    dwin_apply_time_brightness(&night);
    dwin_apply_time_brightness(&night);
    dwin_apply_time_brightness(&day);
    dwin_apply_time_brightness(&day);
    const uint8_t expected[] = {
        0xAA, 0x5F, 19, 0xCC, 0x33, 0xC3, 0x3C,
        0xAA, 0x5F, 0xCC, 0x33, 0xC3, 0x3C,
    };
    assert(uart_length == sizeof(expected));
    assert(memcmp(uart_bytes, expected, sizeof(expected)) == 0);
}

static int print_test_line(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int written = dwin_vprintf_at(0x0102U, 0x0304U, 0x1234U, 2U, format, args);
    va_end(args);
    return written;
}

static void test_text_frame(void)
{
    const uint8_t header[] = {0xAAU, 0x98U, 0x03U, 0x04U, 0x01U, 0x02U, 0x00U,
                              0x81U, 0x02U, 0x12U, 0x34U, 0xFFU, 0xFFU};
    const uint8_t footer[] = {0xCCU, 0x33U, 0xC3U, 0x3CU};
    assert(print_test_line("%s %u", "Temp", 22U) == (int)(sizeof(header) + 7U + sizeof(footer)));
    assert(uart_writes == 1U);
    assert(memcmp(uart_bytes, header, sizeof(header)) == 0);
    assert(memcmp(uart_bytes + sizeof(header), "Temp 22", 7U) == 0);
    assert(memcmp(uart_bytes + sizeof(header) + 7U, footer, sizeof(footer)) == 0);

    uart_length = 0U;
    assert(print_test_line("%300s", "") == (int)(sizeof(header) + SIZE_SHOW_BUF - 1U + sizeof(footer)));
    assert(uart_writes == 2U);
    assert(memcmp(uart_bytes + uart_length - sizeof(footer), footer, sizeof(footer)) == 0);

    uart_write_fails = true;
    assert(print_test_line("%s", "retry") == -1 && uart_writes == 3U);
    uart_write_fails = false;
    uart_length = 0U;
    assert(print_test_line("%s", "") == (int)(sizeof(header) + sizeof(footer)));
    assert(uart_writes == 4U);
    assert(memcmp(uart_bytes + sizeof(header), footer, sizeof(footer)) == 0);
}

static void
test_picture_cache(void)
{
    uint8_t last_picture = END_LIST_PIC;
    uart_write_fails = true;
    assert(!dwin_set_picture_if_changed(&last_picture, NO_WEATHER_PIC));
    assert(last_picture == END_LIST_PIC && uart_length == 0);

    uart_write_fails = false;
    assert(dwin_set_picture_if_changed(&last_picture, NO_WEATHER_PIC));
    assert(!dwin_set_picture_if_changed(&last_picture, NO_WEATHER_PIC));
    assert(dwin_set_picture_if_changed(&last_picture, DETAILS_PIC));
    assert(!dwin_set_picture_if_changed(&last_picture, DETAILS_PIC));

    last_picture = END_LIST_PIC;
    assert(dwin_set_picture_if_changed(&last_picture, DETAILS_PIC));
    const uint8_t expected[] = {
        0xAA, 0x70, NO_WEATHER_PIC, 0xCC, 0x33, 0xC3, 0x3C,
        0xAA, 0x70, DETAILS_PIC, 0xCC, 0x33, 0xC3, 0x3C,
        0xAA, 0x70, DETAILS_PIC, 0xCC, 0x33, 0xC3, 0x3C,
    };
    assert(uart_length == sizeof(expected));
    assert(memcmp(uart_bytes, expected, sizeof(expected)) == 0);
}

static void
test_driver(const char *scenario)
{
    if (strcmp(scenario, "driver_commands") == 0) {
        uart_length = 0;
        dwin_fill_area(0x1234, 0x5678, 0x9ABC);
        const uint8_t expected_fill[] = {
            0xAA, 0x73, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xCC, 0x33, 0xC3, 0x3C};
        assert(uart_length == sizeof(expected_fill));
        assert(memcmp(uart_bytes, expected_fill, sizeof(expected_fill)) == 0);

        uart_length = 0;
        dwin_set_picture(AP_PIC);
        dwin_set_picture(DETAILS_PIC);
        dwin_set_picture(DEVICE_INFO_PIC);
        dwin_set_picture(END_LIST_PIC);
        assert(uart_length == 21);
        assert(uart_bytes[2] == AP_PIC);
        assert(uart_bytes[9] == DETAILS_PIC);
        assert(uart_bytes[16] == DEVICE_INFO_PIC);
    } else if (strcmp(scenario, "driver_busy_timeout") == 0) {
        fake_busy_active = true;
        allow_delay       = true;
        fake_ticks        = 0;
        delay_calls       = 0;
        uart_length       = 0;
        const uint8_t payload[2] = {0xAA, 0x00};
        assert(dwin_uart_write(payload, sizeof(payload)) == (int)sizeof(payload));
#if DEVICE_DWIN_BUSY_GPIO >= 0
        assert(delay_calls > 0);
#else
        assert(delay_calls == 0);
#endif
        assert(uart_length == sizeof(payload));
        assert(memcmp(uart_bytes, payload, sizeof(payload)) == 0);
    } else {
        abort();
    }
}

int
main(int argc, char **argv)
{
    assert(argc == 2);
    if (strncmp(argv[1], "queue_", 6) == 0) {
        test_show_queue(argv[1]);
    } else if (strcmp(argv[1], "time_and_brightness") == 0) {
        test_time_and_brightness();
    } else if (strcmp(argv[1], "text_frame") == 0) {
        test_text_frame();
    } else if (strcmp(argv[1], "picture_cache") == 0) {
        test_picture_cache();
    } else if (strncmp(argv[1], "driver_", 7) == 0) {
        test_driver(argv[1]);
    } else {
        test_notification(argv[1]);
    }
    return 0;
}
