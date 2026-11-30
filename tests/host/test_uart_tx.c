#include "dwin_common.h"
#include "dwin_uart_phy.h"
#include "dwin_uart_tx.h"

#include <assert.h>
#include <pthread.h>
#include <semaphore.h>

static pthread_mutex_t transaction;
static pthread_t tx_thread;
static pthread_barrier_t start_barrier;
static sem_t request_ready;
static sem_t request_complete;
static void *queued_request;
static TaskFunction_t tx_entry;
static bool fail_task_create;
static char sent[7];
static size_t sent_count;

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size)
{
    assert(length == 1U && item_size == sizeof(queued_request));
    assert(sem_init(&request_ready, 0, 0) == 0);
    return &queued_request;
}

void vQueueDelete(QueueHandle_t queue)
{
    assert(queue == &queued_request && sem_destroy(&request_ready) == 0);
}

int xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout)
{
    assert(queue == &queued_request && timeout == 0);
    memcpy(&queued_request, item, sizeof(queued_request));
    assert(sem_post(&request_ready) == 0);
    return pdTRUE;
}

int xQueueReceive(QueueHandle_t queue, void *item, TickType_t timeout)
{
    assert(queue == &queued_request && timeout == portMAX_DELAY);
    assert(sem_wait(&request_ready) == 0);
    if (queued_request == NULL) {
        pthread_exit(NULL);
    }
    memcpy(item, &queued_request, sizeof(queued_request));
    return pdTRUE;
}

SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void)
{
    pthread_mutexattr_t attr;
    assert(pthread_mutexattr_init(&attr) == 0);
    assert(pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE) == 0);
    assert(pthread_mutex_init(&transaction, &attr) == 0);
    assert(pthread_mutexattr_destroy(&attr) == 0);
    return &transaction;
}

SemaphoreHandle_t xSemaphoreCreateBinary(void)
{
    assert(sem_init(&request_complete, 0, 0) == 0);
    return &request_complete;
}

void vSemaphoreDelete(SemaphoreHandle_t semaphore)
{
    if (semaphore == &transaction) {
        assert(pthread_mutex_destroy(&transaction) == 0);
    } else {
        assert(semaphore == &request_complete && sem_destroy(&request_complete) == 0);
    }
}

int xSemaphoreTakeRecursive(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    assert(semaphore == &transaction && timeout == portMAX_DELAY);
    assert(pthread_mutex_lock(&transaction) == 0);
    return pdTRUE;
}

int xSemaphoreGiveRecursive(SemaphoreHandle_t semaphore)
{
    assert(semaphore == &transaction && pthread_mutex_unlock(&transaction) == 0);
    return pdTRUE;
}

int xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout)
{
    assert(semaphore == &request_complete && timeout == portMAX_DELAY);
    assert(sem_wait(&request_complete) == 0);
    return pdTRUE;
}

int xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    assert(semaphore == &request_complete && sem_post(&request_complete) == 0);
    return pdTRUE;
}

static void *run_tx(void *arg)
{
    tx_entry(arg);
    return NULL;
}

int xTaskCreate(TaskFunction_t task, const char *name, uint32_t stack, void *arg,
                UBaseType_t priority, void *handle)
{
    (void)stack;
    assert(strcmp(name, "dwin_tx") == 0 && priority == 6U && handle == NULL);
    if (fail_task_create) {
        return pdFALSE;
    }
    tx_entry = task;
    return pthread_create(&tx_thread, NULL, run_tx, arg) == 0 ? pdTRUE : pdFALSE;
}

int dwin_uart_write_physical(const void *data, size_t length)
{
    const char *bytes = data;
    assert(pthread_equal(pthread_self(), tx_thread) != 0);
    assert(length == 1U);
    if (*bytes == '!') {
        return -1;
    }
    assert(sent_count < sizeof(sent) - 1U);
    sent[sent_count++] = *bytes;
    return 1;
}

static void *send_transaction(void *arg)
{
    const char *frame = arg;
    const int ready = pthread_barrier_wait(&start_barrier);
    assert(ready == 0 || ready == PTHREAD_BARRIER_SERIAL_THREAD);
    dwin_uart_tx_begin();
    for (size_t i = 0U; frame[i] != '\0'; i++) {
        const char payload = frame[i];
        assert(dwin_uart_write(&payload, sizeof(payload)) == 1);
    }
    dwin_uart_tx_end();
    return NULL;
}

int main(void)
{
    assert(dwin_uart_write("x", 1U) == -1);
    fail_task_create = true;
    assert(dwin_uart_tx_init(6U) == ESP_ERR_NO_MEM);
    fail_task_create = false;
    assert(dwin_uart_tx_init(6U) == ESP_OK);
    assert(dwin_uart_tx_init(6U) == ESP_OK);
    assert(dwin_uart_write(NULL, 0U) == 0);
    assert(dwin_uart_write(NULL, 1U) == -1);
    assert(dwin_uart_write("!", 1U) == -1);

    char first[] = "abc", second[] = "XYZ";
    pthread_t producers[2];
    assert(pthread_barrier_init(&start_barrier, NULL, 2) == 0);
    assert(pthread_create(&producers[0], NULL, send_transaction, first) == 0);
    assert(pthread_create(&producers[1], NULL, send_transaction, second) == 0);
    assert(pthread_join(producers[0], NULL) == 0);
    assert(pthread_join(producers[1], NULL) == 0);
    assert(pthread_barrier_destroy(&start_barrier) == 0);
    assert(strcmp(sent, "abcXYZ") == 0 || strcmp(sent, "XYZabc") == 0);

    queued_request = NULL;
    assert(sem_post(&request_ready) == 0);
    assert(pthread_join(tx_thread, NULL) == 0);
    vQueueDelete(&queued_request);
    vSemaphoreDelete(&request_complete);
    vSemaphoreDelete(&transaction);
    return 0;
}
