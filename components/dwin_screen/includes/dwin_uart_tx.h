#pragma once

#include <stddef.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

esp_err_t dwin_uart_tx_init(UBaseType_t priority);
void dwin_uart_tx_begin(void);
void dwin_uart_tx_end(void);
int dwin_uart_write(const void *data, size_t length);
