#pragma once

#include <stdint.h>

int64_t
esp_timer_get_time(void);

#include "esp_err.h"
#include <stdbool.h>

typedef struct host_timer *esp_timer_handle_t;
typedef struct {
    void (*callback)(void *);
    void *arg;
    const char *name;
} esp_timer_create_args_t;

esp_err_t
esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *timer);
bool
esp_timer_is_active(esp_timer_handle_t timer);
esp_err_t
esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period);
esp_err_t
esp_timer_stop(esp_timer_handle_t timer);
esp_err_t
esp_timer_delete(esp_timer_handle_t timer);
