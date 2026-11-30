#include "dwin_timer.h"

#define MAX_PERIODIC_EVENTS 64

static esp_timer_handle_t periodic_timer;
static SemaphoreHandle_t timer_lifecycle_mutex;
static periodic_event_t list_periodic_events[MAX_PERIODIC_EVENTS];
static portMUX_TYPE periodic_timers_s = portMUX_INITIALIZER_UNLOCKED;

static void periodic_timer_cb(void *arg);

esp_err_t
dwin_timer_init(void)
{
    timer_lifecycle_mutex = xSemaphoreCreateMutex();
    return timer_lifecycle_mutex != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

void
dwin_timer_remove_periodic_event(uint8_t command)
{
    xSemaphoreTake(timer_lifecycle_mutex, portMAX_DELAY);
    taskENTER_CRITICAL(&periodic_timers_s);
    for (int i = 0; i < MAX_PERIODIC_EVENTS; i++) {
        if (list_periodic_events[i].command == command) {
            list_periodic_events[i] = (periodic_event_t){0};
            break;
        }
    }
    taskEXIT_CRITICAL(&periodic_timers_s);
    xSemaphoreGive(timer_lifecycle_mutex);
}

void
dwin_timer_set_new_command(uint8_t command)
{
    const dwin_command_t message = {.command = command, .symbol = 0U};
    if (direct_queue == NULL ||
        xQueueSend(direct_queue, &message, pdMS_TO_TICKS(300)) != pdTRUE) {
        ESP_LOGW("Timer", "Could not queue command 0x%02x", command);
    }
}

esp_err_t
dwin_timer_set_periodic_event(uint8_t command, size_t sec, int mode)
{
    if (command == 0 || sec == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(timer_lifecycle_mutex, portMAX_DELAY);
    taskENTER_CRITICAL(&periodic_timers_s);
    periodic_event_t *item = NULL, *empty = NULL;
    for (int i = 0; i < MAX_PERIODIC_EVENTS; i++) {
        if (list_periodic_events[i].command == command) {
            item = &list_periodic_events[i];
            break;
        }
        if (empty == NULL && list_periodic_events[i].command == 0) {
            empty = &list_periodic_events[i];
        }
    }
    if (item == NULL) {
        item = empty;
    }
    if (item == NULL) {
        taskEXIT_CRITICAL(&periodic_timers_s);
        xSemaphoreGive(timer_lifecycle_mutex);
        return ESP_FAIL;
    }
    const periodic_event_t previous = *item;
    *item = (periodic_event_t){.time = sec, .time_init = sec, .command = command, .mode = mode};
    taskEXIT_CRITICAL(&periodic_timers_s);

    esp_err_t err = ESP_OK;
    if (periodic_timer == NULL) {
        const esp_timer_create_args_t args = {.callback = periodic_timer_cb, .name = "periodic"};
        esp_timer_handle_t handle;
        err = esp_timer_create(&args, &handle);
        if (err == ESP_OK) {
            periodic_timer = handle;
        }
    }
    if (err == ESP_OK && !esp_timer_is_active(periodic_timer)) {
        err = esp_timer_start_periodic(periodic_timer, 1000000);
    }
    if (err != ESP_OK) {
        taskENTER_CRITICAL(&periodic_timers_s);
        *item = previous;
        taskEXIT_CRITICAL(&periodic_timers_s);
    }
    xSemaphoreGive(timer_lifecycle_mutex);
    return err;
}

static void
periodic_timer_cb(void *arg)
{
    (void)arg;
    uint8_t pending[MAX_PERIODIC_EVENTS];
    size_t pending_count = 0;

    taskENTER_CRITICAL(&periodic_timers_s);
    for (size_t i = 0; i < MAX_PERIODIC_EVENTS; i++) {
        periodic_event_t *item = &list_periodic_events[i];
        if (item->command != 0 && item->time != 0) {
            item->time--;
            if (item->time == 0) {
                pending[pending_count++] = (uint8_t)item->command;
                if (item->mode == RELOAD_COUNT) {
                    item->time = item->time_init;
                } else {
                    *item = (periodic_event_t){0};
                }
            }
        }
    }
    taskEXIT_CRITICAL(&periodic_timers_s);

    for (size_t i = 0; i < pending_count; i++) {
        const dwin_command_t message = {.command = pending[i], .symbol = 0U};
        if (direct_queue == NULL || xQueueSend(direct_queue, &message, 0) != pdTRUE) {
            ESP_LOGW("Timer", "Dropped timer command 0x%02x", pending[i]);
        }
    }
}

static esp_err_t
stop_event_timer_locked(void)
{
    if (periodic_timer != NULL && esp_timer_is_active(periodic_timer)) {
        return esp_timer_stop(periodic_timer);
    }
    return ESP_OK;
}

void
stop_event_timer(void)
{
    xSemaphoreTake(timer_lifecycle_mutex, portMAX_DELAY);
    const esp_err_t err = stop_event_timer_locked();
    xSemaphoreGive(timer_lifecycle_mutex);
    if (err != ESP_OK) {
        ESP_LOGW("Timer", "Could not stop periodic timer: %s", esp_err_to_name(err));
    }
}

void
remove_event_timer(void)
{
    xSemaphoreTake(timer_lifecycle_mutex, portMAX_DELAY);
    esp_err_t err = stop_event_timer_locked();
    if (err == ESP_OK && periodic_timer != NULL) {
        err = esp_timer_delete(periodic_timer);
        if (err == ESP_OK) {
            periodic_timer = NULL;
        }
    }
    xSemaphoreGive(timer_lifecycle_mutex);
    if (err != ESP_OK) {
        ESP_LOGW("Timer", "Could not stop or delete periodic timer: %s", esp_err_to_name(err));
    }
}
