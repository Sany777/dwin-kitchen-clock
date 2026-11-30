#pragma once

#include "freertos/FreeRTOS.h"

typedef void *EventGroupHandle_t;
typedef uint32_t EventBits_t;

EventBits_t
xEventGroupGetBits(EventGroupHandle_t group);
EventBits_t
xEventGroupSetBits(EventGroupHandle_t group, EventBits_t bits);
EventBits_t
xEventGroupClearBits(EventGroupHandle_t group, EventBits_t bits);
EventBits_t
xEventGroupWaitBits(
    EventGroupHandle_t group, EventBits_t bits, bool clear_on_exit, bool wait_for_all, TickType_t timeout);
