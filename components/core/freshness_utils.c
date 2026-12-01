#include "freshness_utils.h"

bool timestamp_is_fresh(int64_t updated_at, int64_t now, int64_t max_age) {
  return updated_at > 0 && now >= updated_at && max_age >= 0 &&
         now - updated_at <= max_age;
}

bool dwin_panel_sample_is_current(int64_t updated_at_us, int64_t now_us) {
  return timestamp_is_fresh(updated_at_us, now_us, DWIN_PANEL_CACHE_MAX_AGE_US);
}
