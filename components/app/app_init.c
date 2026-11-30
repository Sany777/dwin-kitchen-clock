#include "dwin_init.h"
#include "dwin_events.h"
#include "dwin_help.h"
#include "show_screen_handlers.h"
#include "dwin_uart.h"
#include "nvs_flash.h"
#include "dwin_memory.h"
#include "wifi_dwin.h"
#include "dwin_timer.h"
#include "dwin_drivers.h"
#include "show_data.h"

ESP_EVENT_DEFINE_BASE(WIFI_SET_EVENTS);
ESP_EVENT_DEFINE_BASE(SNTP_EVENTS);

const task_dwin_t service_tasks[SIZE_SERVICE_TASK] = {
    {.pTask = task_show, .priority = PRIORITY_SHOW, .stack = 4000},
    {.pTask = task_direction, .priority = PRIORITY_FAST_SERVICE, .stack = 8000},
    {.pTask = task_service, .priority = PRIORITY_FAST_SERVICE, .stack = 8000},
    {.pTask = task_uart_event, .priority = PRIORITY_UART, .stack = 4000}};

static const char *const service_task_names[SIZE_SERVICE_TASK] = {
    "dwin_show", "dwin_dir", "dwin_net", "dwin_uart"};

EventGroupHandle_t dwin_event_group;
QueueHandle_t dwin_uart_events_queue = NULL, direct_queue = NULL,
              service_queue = NULL, show_queue = NULL;
SemaphoreHandle_t dwin_display_mutex = NULL;
SemaphoreHandle_t dwin_data_mutex = NULL;

void
kitchen_clock_init(void)
{
    static dwin_data_t main_data_inst;
    dwin_data_t *main_data = &main_data_inst;
    memset(main_data, 0, sizeof(dwin_data_t));
    dwin_event_group = xEventGroupCreate();
    direct_queue     = xQueueCreate(SIZE_QUEUE_DIRECT, sizeof(dwin_command_t));
    show_queue       = xQueueCreate(3, sizeof(show_queue_data_t));
    dwin_display_mutex = xSemaphoreCreateMutex();
    dwin_data_mutex    = xSemaphoreCreateMutex();
    service_queue    = xQueueCreate(SIZE_QUEUE_DIRECT, sizeof(uint8_t));
    assert(show_queue);
    assert(dwin_display_mutex);
    assert(dwin_data_mutex);
    assert(service_queue);
    assert(dwin_event_group);
    assert(direct_queue);
    ESP_ERROR_CHECK(dwin_timer_init());
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    for (size_t i = 0U; i < sizeof(main_data->notif_data); i += 2U) {
        main_data->notif_data[i] = 100U;
    }
    dwin_memory_read_all(main_data);
    int32_t offset;
    dwin_memory_read_offset(&offset);
    wifi_dwin_set_timezone(offset);
    init_uart();
    ESP_ERROR_CHECK(dwin_uart_tx_init(PRIORITY_UART));
    wifi_stack_init();
    for (int i = 0; i < SIZE_SERVICE_TASK; i++) {
        if (xTaskCreate(service_tasks[i].pTask, service_task_names[i],
                        service_tasks[i].stack, (void *const)main_data,
                        service_tasks[i].priority, NULL) != pdTRUE) {
            show_data_send_message("No enough memory. Task no create");
            vTaskDelay(10000);
            esp_restart();
        };
    }
    dwin_help_init_currency_val(main_data);
    dwin_timer_set_new_command(START_STA);
    EventBits_t xEventGroup = xEventGroupGetBits(dwin_event_group);
    xEventGroupSetBits(dwin_event_group, BIT_PROCESS);
    dwin_set_picture(NO_WEATHER_PIC);
    ESP_LOGI("DWIN", "Starting welcome screen");
    welcome();
    ESP_LOGI("DWIN", "Welcome screen finished");

    bool dwin_response_received = false;
    for (uint8_t attempt = 0; attempt < 3 && !dwin_response_received; attempt++) {
        xEventGroupClearBits(dwin_event_group, BIT_DWIN_RESPONSE_OK);
        dwin_send_hello();
        xEventGroup = xEventGroupWaitBits(dwin_event_group, BIT_DWIN_RESPONSE_OK,
                                          false, false, pdMS_TO_TICKS(1000));
        dwin_response_received = (xEventGroup & BIT_DWIN_RESPONSE_OK) != 0;
    }
    if (!dwin_response_received) {
        ESP_LOGW("DWIN", "No response to startup handshake; continuing startup");
    }
    xEventGroup = xEventGroupGetBits(dwin_event_group);
    if (xEventGroup & BIT_SNTP_ALLOW) {
        dwin_timer_set_new_command(INIT_SNTP);
        xEventGroup = xEventGroupWaitBits(dwin_event_group, BIT_PROCESS, true, true, 3000);
    }
    if (!(xEventGroup & BIT_CON_STA_OK) || !(xEventGroup & BIT_SNTP_ALLOW)) {
        vTaskDelay(1000);
        dwin_clock_get();
    }

    dwin_timer_set_new_command(MAIN_SCREEN);
    vTaskDelay(200);
    dwin_timer_set_periodic_event(UPDATE_CURRENCY, 60 * 60, RELOAD_COUNT);
    dwin_timer_set_new_command(UPDATE_CURRENCY);
}
