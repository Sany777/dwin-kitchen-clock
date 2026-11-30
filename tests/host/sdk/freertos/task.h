#pragma once

#include "freertos/FreeRTOS.h"

void
vTaskDelay(TickType_t ticks);

int xTaskCreate(TaskFunction_t task, const char *name, uint32_t stack, void *arg,
                UBaseType_t priority, void *handle);
