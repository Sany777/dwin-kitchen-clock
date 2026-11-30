#pragma once

#include "freertos/FreeRTOS.h"

typedef void *QueueHandle_t;

int
xQueueSend(QueueHandle_t queue, const void *item, TickType_t timeout);
int
xQueueReceive(QueueHandle_t queue, void *item, TickType_t timeout);
int
xQueueReset(QueueHandle_t queue);

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size);
void vQueueDelete(QueueHandle_t queue);
