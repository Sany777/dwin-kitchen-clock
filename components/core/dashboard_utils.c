#include "dashboard_utils.h"

bool dashboard_data_age_minutes(int64_t updated_at_us, int64_t now_us, int64_t *minutes)
{
    if (updated_at_us <= 0 || now_us < updated_at_us) {
        return false;
    }
    *minutes = (now_us - updated_at_us) / INT64_C(60000000);
    return true;
}

bool dashboard_next_rain(const uint8_t *probabilities, size_t count,
                         int64_t first_slot_epoch, int64_t now_epoch,
                         uint8_t *probability, int64_t *slot_epoch)
{
    const int64_t interval_seconds = INT64_C(10800);
    if (first_slot_epoch <= 0 || now_epoch <= 0) {
        return false;
    }
    int64_t slot = first_slot_epoch;
    for (size_t i = 0U; i < count; i++) {
        if (slot >= now_epoch) {
            if (slot - now_epoch > 2 * interval_seconds) {
                break;
            }
            if (probabilities[i] >= 60U && probabilities[i] <= 100U) {
                *probability = probabilities[i];
                *slot_epoch = slot;
                return true;
            }
        }
        if (slot > INT64_MAX - interval_seconds) {
            break;
        }
        slot += interval_seconds;
    }
    return false;
}

bool dashboard_next_reminder(const uint8_t *schedule, size_t slots_per_day,
                             int weekday, int hour, int minute,
                             unsigned int *minutes_until)
{
    if (weekday < 0 || weekday >= 7 || hour < 0 || hour >= 24 || minute < 0 || minute >= 60 ||
        slots_per_day > SIZE_MAX / 14U) {
        return false;
    }

    const unsigned int current = (unsigned int)(hour * 60 + minute);
    unsigned int best = 10081U;
    for (unsigned int day = 0U; day < 7U; day++) {
        const size_t offset = ((unsigned int)weekday + day) % 7U * slots_per_day * 2U;
        for (size_t i = 0U; i < slots_per_day; i++) {
            const uint8_t saved_hour = schedule[offset + i * 2U];
            const uint8_t saved_minute = schedule[offset + i * 2U + 1U];
            if (saved_hour < 24U && saved_minute < 60U) {
                const unsigned int target = day * 1440U + saved_hour * 60U + saved_minute;
                const unsigned int distance = target >= current ? target - current : 10080U - current + target;
                if (distance < best) {
                    best = distance;
                }
            }
        }
    }
    if (best > 10080U) {
        return false;
    }
    *minutes_until = best;
    return true;
}
