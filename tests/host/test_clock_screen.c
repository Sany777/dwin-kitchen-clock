#include "screen_handlers.h"
#include "dwin_drivers.h"
#include "dwin_help.h"
#include "dwin_memory.h"
#include "dwin_timer.h"

#include <assert.h>

static struct tm system_time;
static struct tm last_render;
static int32_t stored_offset;
static int32_t rendered_offset;
static int32_t applied_offset;
static EventBits_t event_bits;
static unsigned int writes;
static unsigned int rtc_requests;
static unsigned int flags_saved;
static unsigned int frames;
static unsigned int delays;
static unsigned int renders;
static uint8_t direct_command;

EventGroupHandle_t dwin_event_group = &event_bits;
QueueHandle_t service_queue = &rtc_requests;

void wifi_dwin_get_time_tm(struct tm *local_time)
{
    *local_time = system_time;
}

void wifi_dwin_set_time_tm(struct tm *local_time)
{
    assert(local_time->tm_isdst == -1);
    system_time = *local_time;
    writes++;
}

void wifi_dwin_set_timezone(int offset)
{
    applied_offset = offset;
}

void dwin_memory_read_offset(int32_t *offset)
{
    *offset = stored_offset;
}

void dwin_memory_write_offset(int32_t offset)
{
    stored_offset = offset;
}

void dwin_memory_write(const dwin_data_t *data, data_identification_t setting)
{
    assert(data != NULL && setting == DATA_FLAGS);
    flags_saved++;
}

EventBits_t xEventGroupGetBits(EventGroupHandle_t group)
{
    assert(group == dwin_event_group);
    return event_bits;
}

EventBits_t xEventGroupSetBits(EventGroupHandle_t group, EventBits_t flags)
{
    assert(group == dwin_event_group);
    event_bits |= flags;
    return event_bits;
}

EventBits_t xEventGroupClearBits(EventGroupHandle_t group, EventBits_t flags)
{
    assert(group == dwin_event_group);
    const EventBits_t previous = event_bits;
    event_bits &= ~flags;
    return previous;
}

int xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    assert(queue == service_queue && timeout == 0U);
    assert(*(const uint8_t *)item == REQUEST_DWIN_RTC);
    rtc_requests++;
    return pdTRUE;
}

void dwin_timer_set_new_command(uint8_t command)
{
    direct_command = command;
}

bool dwin_set_picture(uint8_t picture)
{
    assert(picture == CLOCK_PIC);
    frames++;
    return true;
}

void vTaskDelay(TickType_t delay)
{
    assert(delay == DELAY_CHANGE_PIC);
    delays++;
}

void show_screen(int32_t key, const void *payload, size_t length)
{
    assert(length == sizeof(last_render));
    memcpy(&last_render, payload, length);
    rendered_offset = key;
    renders++;
}

int main(void)
{
    dwin_data_t data = {0};
    system_time = (struct tm){.tm_year = 124, .tm_mon = 1, .tm_mday = 29, .tm_hour = 2, .tm_min = 5};
    stored_offset = 23;

    screen_handler_clock(&data, KEY_INIT, 0U);
    assert(last_render.tm_year == 24 && last_render.tm_mon == 2 && last_render.tm_mday == 29);
    screen_handler_clock(&data, KEY_INCREMENT, 0U);
    assert(rendered_offset == 0);
    screen_handler_clock(&data, KEY_DECREMENT, 0U);
    assert(rendered_offset == -1);

    screen_handler_clock(&data, KEY_START_AREA + AREA_HOUR, 0U);
    screen_handler_clock(&data, 0U, '4');
    assert(last_render.tm_hour == 0);
    screen_handler_clock(&data, 0U, '8');
    assert(last_render.tm_hour == 8);

    screen_handler_clock(&data, KEY_START_AREA + AREA_YEAR, 0U);
    screen_handler_clock(&data, 0U, '2');
    screen_handler_clock(&data, 0U, '5');
    assert(last_render.tm_year == 25 && last_render.tm_mday == 29);
    screen_handler_clock(&data, KEY_ENTER, 0U);
    assert(writes == 0U && stored_offset == 23);
    assert(last_render.tm_year == 25 && last_render.tm_mday == 29);

    screen_handler_clock(&data, KEY_START_AREA + AREA_DAY, 0U);
    screen_handler_clock(&data, 0U, '0');
    assert(last_render.tm_mday == 1);
    screen_handler_clock(&data, KEY_ENTER, 0U);
    assert(writes == 1U && applied_offset == -1 && stored_offset == -1);
    assert(system_time.tm_year == 125 && system_time.tm_mon == 1 && system_time.tm_mday == 1);
    assert(last_render.tm_year == 25 && last_render.tm_mon == 2);

    screen_handler_clock(&data, KEY_SYNC, 0U);
    assert(rtc_requests == 1U && direct_command == 0U);
    screen_handler_clock(&data, KEY_TOGGLE_1, 0U);
    assert((event_bits & BIT_SNTP_ALLOW) != 0U && flags_saved == 1U);
    screen_handler_clock(&data, KEY_SYNC, 0U);
    assert(rtc_requests == 1U && direct_command == INIT_SNTP);

    screen_handler_clock(&data, UPDATE_TIME_COMPLETE, 0U);
    assert(frames == 1U && delays == 1U);
    const unsigned int before_close = renders;
    screen_handler_clock(&data, KEY_CLOSE, '9');
    assert(renders == before_close);
    stored_offset = -23;
    screen_handler_clock(&data, KEY_DECREMENT, 0U);
    assert(rendered_offset == 0 && renders == before_close + 1U);
    return 0;
}
