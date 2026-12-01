#pragma once

#include "cJSON.h"
#include "dwin_data_types.h"

bool dwin_parse_weather_forecast(const cJSON *json, weather_data_t *forecast);
bool dwin_parse_currency_rates(const cJSON *json, currency_t *rates);
