#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool dashboard_data_age_minutes(int64_t updated_at_us, int64_t now_us, int64_t *minutes);
bool dashboard_next_rain(const uint8_t *probabilities, size_t count,
                         int64_t first_slot_epoch, int64_t now_epoch,
                         uint8_t *probability, int64_t *slot_epoch);
bool dashboard_next_reminder(const uint8_t *schedule, size_t slots_per_day,
                             int weekday, int hour, int minute,
                             unsigned int *minutes_until);
