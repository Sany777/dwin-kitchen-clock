#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#define AGENDA_TEXT_CAPACITY 512U
#define AGENDA_TITLE_CAPACITY 25U
#define AGENDA_MAX_ENTRIES 12U

typedef struct {
    unsigned int minutes_until;
    unsigned int hour;
    unsigned int minute;
    char title[AGENDA_TITLE_CAPACITY];
} agenda_event_t;

bool agenda_validate(const char *text);
size_t agenda_upcoming(const char *text, const struct tm *now, agenda_event_t events[2]);
