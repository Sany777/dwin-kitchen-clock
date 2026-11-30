#pragma once

#define ESP_EVENT_DECLARE_BASE(id) extern const char *id

#include "esp_err.h"
#include "esp_event_base.h"
#include <stdint.h>

typedef void (*esp_event_handler_t)(void *, esp_event_base_t, int32_t, void *);
esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t event,
                                     esp_event_handler_t callback, void *arg);
esp_err_t esp_event_handler_unregister(esp_event_base_t base, int32_t event,
                                       esp_event_handler_t callback);
