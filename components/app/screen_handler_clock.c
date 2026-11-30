#include "screen_handlers.h"

#include "dwin_drivers.h"
#include "dwin_help.h"
#include "dwin_memory.h"
#include "dwin_timer.h"

typedef struct {
    struct tm display_time;
    int32_t utc_offset_hours;
    bool initialized;
} clock_screen_state_t;

static clock_screen_state_t clock_state;

static void read_display_time(struct tm *display_time)
{
    wifi_dwin_get_time_tm(display_time);
    display_time->tm_year %= 100;
    display_time->tm_mon++;
}

static void initialize_clock_screen(void)
{
    dwin_memory_read_offset(&clock_state.utc_offset_hours);
    if (clock_state.utc_offset_hours < -23 || clock_state.utc_offset_hours > 23) {
        clock_state.utc_offset_hours = 0;
    }
    read_display_time(&clock_state.display_time);
    clock_state.initialized = true;
}

static int days_in_display_month(const struct tm *display_time)
{
    const int month = display_time->tm_mon;
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && display_time->tm_year % 4 != 0) {
        return 28;
    }
    return MONTH_DAY[month - 1];
}

static int append_clock_digit(int previous, int digit, int limit)
{
    const int value = GET_NEW_MIN_SEC_VALUE(previous, digit);
    return value <= limit ? value : 0;
}

static void edit_clock_field(struct tm *display_time, uint8_t area, int digit)
{
    switch (area) {
    case AREA_YEAR:
        display_time->tm_year = display_time->tm_year > 10 ? digit : display_time->tm_year * 10 + digit;
        break;
    case AREA_MONTH:
        if (display_time->tm_mon == 1 && digit < 3) {
            display_time->tm_mon = 10 + digit;
        } else {
            display_time->tm_mon = digit == 0 ? 1 : digit;
        }
        break;
    case AREA_DAY: {
        const int day = display_time->tm_mday % 10 * 10 + digit;
        display_time->tm_mday = day >= 1 && day <= days_in_display_month(display_time) ? day : 1;
        break;
    }
    case AREA_HOUR:
        display_time->tm_hour = append_clock_digit(display_time->tm_hour, digit, MAX_HOUR);
        break;
    case AREA_MIN:
        display_time->tm_min = append_clock_digit(display_time->tm_min, digit, MAX_MIN_SEC);
        break;
    case AREA_SEC:
        display_time->tm_sec = append_clock_digit(display_time->tm_sec, digit, MAX_MIN_SEC);
        break;
    default:
        break;
    }
}

static void apply_clock_settings(void)
{
    const struct tm *display_time = &clock_state.display_time;
    if (display_time->tm_year < 23 || display_time->tm_year > 99 ||
        display_time->tm_mday < 1 || display_time->tm_mday > days_in_display_month(display_time)) {
        ESP_LOGW("Clock", "Invalid manual date; keeping current clock settings");
        return;
    }

    struct tm edited_time = *display_time;
    edited_time.tm_year += 100;
    edited_time.tm_mon--;
    edited_time.tm_isdst = -1;
    dwin_memory_write_offset(clock_state.utc_offset_hours);
    wifi_dwin_set_timezone(clock_state.utc_offset_hours);
    wifi_dwin_set_time_tm(&edited_time);
    read_display_time(&clock_state.display_time);
}

static void request_clock_sync(void)
{
    if ((xEventGroupGetBits(dwin_event_group) & BIT_SNTP_ALLOW) != 0U) {
        dwin_timer_set_new_command(INIT_SNTP);
    } else {
        const uint8_t request = REQUEST_DWIN_RTC;
        if (xQueueSend(service_queue, &request, 0) != pdTRUE) {
            ESP_LOGW("Clock", "Service queue full; RTC request dropped");
        }
    }
}

static void toggle_sntp(dwin_data_t *data)
{
    if ((xEventGroupGetBits(dwin_event_group) & BIT_SNTP_ALLOW) != 0U) {
        xEventGroupClearBits(dwin_event_group, BIT_SNTP_ALLOW);
    } else {
        xEventGroupSetBits(dwin_event_group, BIT_SNTP_ALLOW);
    }
    dwin_memory_write(data, DATA_FLAGS);
}

static void handle_clock_command(dwin_data_t *data, uint8_t command)
{
    switch (command) {
    case KEY_ENTER:
        apply_clock_settings();
        break;
    case KEY_SYNC:
        request_clock_sync();
        break;
    case KEY_TOGGLE_1:
        toggle_sntp(data);
        break;
    case KEY_INCREMENT:
        clock_state.utc_offset_hours = clock_state.utc_offset_hours < 23 ? clock_state.utc_offset_hours + 1 : 0;
        break;
    case KEY_DECREMENT:
        clock_state.utc_offset_hours = clock_state.utc_offset_hours > -23 ? clock_state.utc_offset_hours - 1 : 0;
        break;
    case KEY_INIT:
        read_display_time(&clock_state.display_time);
        break;
    case UPDATE_TIME_COMPLETE:
        read_display_time(&clock_state.display_time);
        dwin_set_picture(CLOCK_PIC);
        vTaskDelay(DELAY_CHANGE_PIC);
        break;
    default:
        break;
    }
}

void screen_handler_clock(dwin_data_t *data, uint8_t command, uint8_t symbol)
{
    if (command == KEY_CLOSE) {
        clock_state.initialized = false;
        return;
    }
    if (!clock_state.initialized) {
        initialize_clock_screen();
    }

    if (KEY_IS_AREA_CLOCK(command)) {
        data->area = (uint8_t)GET_AREA_VALUE(command);
    } else if (KEY_IS_NUMBER(symbol)) {
        edit_clock_field(&clock_state.display_time, data->area, GET_NUMBER(symbol));
    } else {
        handle_clock_command(data, command);
    }

    show_screen(clock_state.utc_offset_hours, &clock_state.display_time, sizeof(clock_state.display_time));
}
