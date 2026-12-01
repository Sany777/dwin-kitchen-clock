#pragma once

#include <stdbool.h>
#include <stdint.h>

bool timestamp_is_fresh(int64_t updated_at, int64_t now, int64_t max_age);

#define DWIN_PANEL_CACHE_MAX_AGE_US INT64_C(10800000000)
bool dwin_panel_sample_is_current(int64_t updated_at_us, int64_t now_us);
