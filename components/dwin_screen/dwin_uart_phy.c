#include "dwin_uart_phy.h"
#include "dwin_common.h"
#include "driver/gpio.h"
#include "driver/uart.h"

int dwin_uart_write_physical(const void *data, size_t length)
{
#if DEVICE_DWIN_BUSY_GPIO >= 0
    const TickType_t start_tick = xTaskGetTickCount();
    const TickType_t timeout_ticks = pdMS_TO_TICKS(500);
    while (gpio_get_level(DEVICE_DWIN_BUSY_GPIO) == DEVICE_DWIN_BUSY_LEVEL) {
        if ((xTaskGetTickCount() - start_tick) >= timeout_ticks) {
            ESP_LOGW("DWIN", "BUSY pin timeout");
            break;
        }
        vTaskDelay(1);
    }
#endif
    return uart_write_bytes(DEVICE_DWIN_UART_PORT, data, length);
}
