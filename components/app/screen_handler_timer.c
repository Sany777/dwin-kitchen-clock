#include "screen_handlers.h"

#include "dwin_drivers.h"
#include "dwin_help.h"
#include "dwin_timer.h"

static uint8_t selected_timer_area;
static unsigned int buzzer_signals_left = NUMBER_SIG_BUZ;

static void set_displayed_duration(dwin_data_t *data, int64_t remaining_us)
{
    const int64_t seconds = remaining_us > 0 ? (remaining_us + 999999) / 1000000 : 0;
    data->timer_data[INDEX_HOUR_T] = (int8_t)(seconds / 3600);
    data->timer_data[INDEX_MIN_T] = (int8_t)((seconds / 60) % 60);
    data->timer_data[INDEX_SEC_T] = (int8_t)(seconds % 60);
}

static void restore_default_duration(dwin_data_t *data)
{
    set_displayed_duration(data, INT64_C(600000000));
    buzzer_signals_left = NUMBER_SIG_BUZ;
}

static void show_timer_stopped(void)
{
    show_screen(KEY_STOP, NULL, 0);
    dwin_timer_set_periodic_event(MAIN_SCREEN, DELAY_AUTOCLOSE, ONLY_ONCE);
}

static void set_timer_deadline(dwin_data_t *data, int64_t deadline_us)
{
    xSemaphoreTake(dwin_data_mutex, portMAX_DELAY);
    data->timer_deadline_us = deadline_us;
    xSemaphoreGive(dwin_data_mutex);
}

static void start_countdown(dwin_data_t *data)
{
    dwin_timer_remove_periodic_event(MAIN_SCREEN);
    dwin_clock_off();
    const int64_t seconds = data->timer_data[INDEX_HOUR_T] * 3600 +
                            data->timer_data[INDEX_MIN_T] * 60 + data->timer_data[INDEX_SEC_T];
    set_timer_deadline(data, esp_timer_get_time() + seconds * 1000000);
    const esp_err_t result = dwin_timer_set_periodic_event(KEY_TIMER_TICK, 1U, RELOAD_COUNT);
    if (result != ESP_OK) {
        set_timer_deadline(data, 0);
        dwin_set_picture(TIMER_STOP_PIC);
        dwin_clock_on(10, 200, WHITE, 2);
        ESP_LOGW("Timer", "Could not start countdown: %s", esp_err_to_name(result));
    } else {
        dwin_set_picture(TIMER_RUN_PIC);
    }
}

static void pause_countdown(dwin_data_t *data)
{
    set_displayed_duration(data, data->timer_deadline_us - esp_timer_get_time());
    dwin_clock_on(10, 200, WHITE, 2);
    dwin_set_picture(TIMER_STOP_PIC);
    dwin_timer_remove_periodic_event(KEY_TIMER_TICK);
    set_timer_deadline(data, 0);
}

static void finish_countdown(dwin_data_t *data, bool timer_visible)
{
    set_displayed_duration(data, 0);
    if (buzzer_signals_left != 0U) {
        if (timer_visible) {
            show_screen(TIMER_RUN, NULL, 0);
        }
        dwin_sound_buzzer(LOUD_BUZZER);
        buzzer_signals_left--;
        return;
    }

    dwin_timer_remove_periodic_event(KEY_TIMER_TICK);
    set_timer_deadline(data, 0);
    restore_default_duration(data);
    if (timer_visible) {
        dwin_set_picture(TIMER_STOP_PIC);
        dwin_clock_on(10, 200, WHITE, 2);
        show_timer_stopped();
    }
}

static void update_countdown(dwin_data_t *data)
{
    if (data->timer_deadline_us == 0) {
        return;
    }
    const bool timer_visible = cur_screen_id == TIMER_SCREEN;
    const int64_t remaining_us = data->timer_deadline_us - esp_timer_get_time();
    if (remaining_us <= 0) {
        finish_countdown(data, timer_visible);
        return;
    }
    if (timer_visible) {
        dwin_set_picture(TIMER_RUN_PIC);
    }
    set_displayed_duration(data, remaining_us);
    if (timer_visible) {
        show_screen(TIMER_RUN, NULL, 0);
    }
}

static void advance_duration_field(dwin_data_t *data, uint8_t area)
{
    switch (area) {
    case AREA_TIMER_HOUR:
        data->timer_data[INDEX_HOUR_T] = (int8_t)((data->timer_data[INDEX_HOUR_T] + 1) % 24);
        break;
    case AREA_TIMER_MIN:
        data->timer_data[INDEX_MIN_T] = (int8_t)(((data->timer_data[INDEX_MIN_T] / 5 + 1) * 5) % 60);
        break;
    case AREA_TIMER_SEC:
        data->timer_data[INDEX_SEC_T] = (int8_t)(((data->timer_data[INDEX_SEC_T] / 10 + 1) * 10) % 60);
        break;
    default:
        break;
    }
}

static void edit_duration(dwin_data_t *data, uint8_t command, uint8_t symbol)
{
    if (KEY_IS_AREA_TIMERS(command)) {
        data->area = (uint8_t)GET_AREA_VALUE(command);
        if (selected_timer_area == data->area) {
            advance_duration_field(data, data->area);
        }
        selected_timer_area = data->area;
    } else if (KEY_IS_NUMBER(symbol)) {
        const int digit = GET_NUMBER(symbol);
        switch (data->area) {
        case AREA_TIMER_HOUR:
            data->timer_data[INDEX_HOUR_T] = GET_NEW_HOUR_VALUE(data->timer_data[INDEX_HOUR_T], digit);
            break;
        case AREA_TIMER_MIN:
            data->timer_data[INDEX_MIN_T] = GET_NEW_MIN_SEC_VALUE(data->timer_data[INDEX_MIN_T], digit);
            break;
        case AREA_TIMER_SEC:
            data->timer_data[INDEX_SEC_T] = GET_NEW_MIN_SEC_VALUE(data->timer_data[INDEX_SEC_T], digit);
            break;
        default:
            break;
        }
    }
}

void screen_handler_timer(dwin_data_t *data, uint8_t command, uint8_t symbol)
{
    const bool running = data->timer_deadline_us > 0;
    switch (command) {
    case KEY_CLOSE:
        dwin_print_end();
        vTaskDelay(pdMS_TO_TICKS(200));
        dwin_clock_off();
        return;
    case KEY_TIMER_TICK:
        update_countdown(data);
        return;
    case KEY_ENTER:
        if (!running) {
            start_countdown(data);
        }
        break;
    case KEY_PAUSA:
        if (running) {
            pause_countdown(data);
        }
        break;
    case KEY_INIT:
        if (running) {
            dwin_set_picture(TIMER_RUN_PIC);
            show_screen(TIMER_RUN, NULL, 0);
            return;
        }
        dwin_clock_on(10, 200, WHITE, 2);
        data->area = AREA_TIMER_MIN;
        selected_timer_area = data->area;
        dwin_set_picture(TIMER_STOP_PIC);
        restore_default_duration(data);
        break;
    default:
        break;
    }

    edit_duration(data, command, symbol);
    if (data->timer_deadline_us > 0) {
        show_screen(TIMER_RUN, NULL, 0);
    } else {
        show_timer_stopped();
    }
}
