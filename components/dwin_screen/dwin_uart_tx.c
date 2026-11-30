#include "dwin_uart_tx.h"
#include "dwin_uart_phy.h"
#include "dwin_common.h"

typedef struct {
    const void *data;
    size_t length;
    int written;
} uart_tx_request_t;

static QueueHandle_t tx_queue;
static SemaphoreHandle_t tx_transaction;
static SemaphoreHandle_t tx_complete;

static void uart_tx_task(void *arg)
{
    (void)arg;
    for (;;) {
        uart_tx_request_t *request;
        if (xQueueReceive(tx_queue, &request, portMAX_DELAY) == pdTRUE) {
            request->written = dwin_uart_write_physical(request->data, request->length);
            xSemaphoreGive(tx_complete);
        }
    }
}

esp_err_t dwin_uart_tx_init(UBaseType_t priority)
{
    if (tx_queue != NULL) {
        return ESP_OK;
    }
    tx_queue = xQueueCreate(1, sizeof(uart_tx_request_t *));
    tx_transaction = xSemaphoreCreateRecursiveMutex();
    tx_complete = xSemaphoreCreateBinary();
    if (tx_queue != NULL && tx_transaction != NULL && tx_complete != NULL &&
        xTaskCreate(uart_tx_task, "dwin_tx", 3072, NULL, priority, NULL) == pdTRUE) {
        return ESP_OK;
    }

    if (tx_complete != NULL) {
        vSemaphoreDelete(tx_complete);
        tx_complete = NULL;
    }
    if (tx_transaction != NULL) {
        vSemaphoreDelete(tx_transaction);
        tx_transaction = NULL;
    }
    if (tx_queue != NULL) {
        vQueueDelete(tx_queue);
        tx_queue = NULL;
    }
    return ESP_ERR_NO_MEM;
}

void dwin_uart_tx_begin(void)
{
    xSemaphoreTakeRecursive(tx_transaction, portMAX_DELAY);
}

void dwin_uart_tx_end(void)
{
    xSemaphoreGiveRecursive(tx_transaction);
}

int dwin_uart_write(const void *data, size_t length)
{
    if (length == 0U) {
        return 0;
    }
    if (data == NULL || tx_queue == NULL) {
        return -1;
    }

    uart_tx_request_t request = {.data = data, .length = length, .written = -1};
    uart_tx_request_t *message = &request;
    dwin_uart_tx_begin();
    if (xQueueSend(tx_queue, &message, 0) == pdTRUE) {
        /* Keep the request and its caller-owned buffer alive until TX finishes. */
        while (xSemaphoreTake(tx_complete, portMAX_DELAY) != pdTRUE) {
        }
    }
    dwin_uart_tx_end();
    return request.written;
}
