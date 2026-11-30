#include "agenda.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    const char agenda[] =
        "2027-01-01 00:20 | New year\r\n"
        "2027-01-02 00:00 | Later\n"
        "2026-12-31 23:00 | Past\n"
        "2026-12-31 23:50 | Review\n"
        "2027-01-01 04:10 | Morning";
    assert(agenda_validate(""));
    assert(agenda_validate(agenda));
    assert(agenda_validate("2028-02-29 00:00 | Leap day"));
    assert(!agenda_validate("2026-02-29 00:00 | Invalid"));
    assert(!agenda_validate("2100-02-29 00:00 | Invalid"));
    assert(!agenda_validate("2026-11-30 24:00 | Invalid"));
    assert(!agenda_validate("2026-11-30 10:60 | Invalid"));
    assert(!agenda_validate("2026-11-30 10:00 | "));
    assert(!agenda_validate("2026-11-30 10:00 | ABCDEFGHIJKLMNOPQRSTUVWXY"));
    assert(!agenda_validate("2026-11-30 10:00 | Line\tbreak"));

    const struct tm now = {.tm_year = 126, .tm_mon = 11, .tm_mday = 31, .tm_hour = 23, .tm_min = 50};
    agenda_event_t events[2];
    assert(agenda_upcoming(agenda, &now, events) == 2U);
    assert(events[0].minutes_until == 0U && strcmp(events[0].title, "Review") == 0);
    assert(events[1].minutes_until == 30U && strcmp(events[1].title, "New year") == 0);

    const struct tm leap_day = {.tm_year = 128, .tm_mon = 1, .tm_mday = 29, .tm_hour = 23, .tm_min = 59};
    assert(agenda_upcoming("2028-03-01 00:01 | Tomorrow", &leap_day, events) == 1U);
    assert(events[0].minutes_until == 2U);
    assert(agenda_upcoming("2026-12-31 23:49 | Already past", &now, events) == 0U);
    assert(agenda_upcoming("", &now, events) == 0U);

    char too_many[AGENDA_TEXT_CAPACITY] = "";
    for (size_t i = 0; i < AGENDA_MAX_ENTRIES; i++) {
        strcat(too_many, "2026-12-31 10:00 | A\n");
    }
    assert(agenda_validate(too_many));
    strcat(too_many, "2026-12-31 10:00 | B\n");
    assert(!agenda_validate(too_many));
    return 0;
}
