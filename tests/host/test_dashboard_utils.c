#include "dashboard_utils.h"

#include <assert.h>

int main(void)
{
    int64_t age = -1;
    assert(!dashboard_data_age_minutes(0, 100, &age) && age == -1);
    assert(!dashboard_data_age_minutes(101, 100, &age) && age == -1);
    assert(dashboard_data_age_minutes(1, INT64_C(900000001), &age) && age == 15);

    const uint8_t probabilities[] = {100U, 55U, 60U, 95U};
    uint8_t probability = 0U;
    int64_t slot = 0;
    assert(dashboard_next_rain(probabilities, 4U, 100000, 100001, &probability, &slot));
    assert(probability == 60U && slot == 121600);
    assert(!dashboard_next_rain(probabilities, 4U, 0, 100001, &probability, &slot));
    assert(!dashboard_next_rain(probabilities, 4U, 100000, 78400 - 1, &probability, &slot));

    const uint8_t schedule[] = {
        0U, 15U, 100U, 0U, 100U, 0U, 25U, 0U, 10U, 66U, 100U, 0U, 22U, 30U,
    };
    unsigned int until = 0U;
    assert(dashboard_next_reminder(schedule, 1U, 6, 23, 50, &until) && until == 25U);
    assert(dashboard_next_reminder(schedule, 1U, 6, 22, 30, &until) && until == 0U);
    assert(dashboard_next_reminder(schedule, 1U, 0, 0, 16, &until) && until == 9974U);
    assert(!dashboard_next_reminder(schedule, 1U, 7, 0, 0, &until));
    assert(!dashboard_next_reminder(schedule, 0U, 0, 0, 0, &until));
    return 0;
}
