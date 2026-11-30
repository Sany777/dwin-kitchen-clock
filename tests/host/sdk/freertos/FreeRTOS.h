#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;
typedef void (*TaskFunction_t)(void *);

#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#define portTICK_PERIOD_MS 1U

#define pdTRUE 1
#define pdFALSE 0
#define portMAX_DELAY UINT32_MAX
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0

void
taskENTER_CRITICAL(portMUX_TYPE *lock);
void
taskEXIT_CRITICAL(portMUX_TYPE *lock);
