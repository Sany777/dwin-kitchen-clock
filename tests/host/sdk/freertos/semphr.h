#pragma once

typedef void *SemaphoreHandle_t;

#include "freertos/FreeRTOS.h"

int
xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t timeout);
int
xSemaphoreGive(SemaphoreHandle_t semaphore);

SemaphoreHandle_t xSemaphoreCreateMutex(void);

SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void);
SemaphoreHandle_t xSemaphoreCreateBinary(void);
int xSemaphoreTakeRecursive(SemaphoreHandle_t semaphore, TickType_t timeout);
int xSemaphoreGiveRecursive(SemaphoreHandle_t semaphore);
void vSemaphoreDelete(SemaphoreHandle_t semaphore);
