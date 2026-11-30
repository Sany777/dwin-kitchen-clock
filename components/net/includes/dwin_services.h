#pragma once

#include "dwin_common.h"

void weather_client_get_currency(dwin_data_t *main_data);
void weather_client_get_weather(dwin_data_t *main_data, uint8_t key);
size_t dwin_services_weather_retry_delay_sec(void);
