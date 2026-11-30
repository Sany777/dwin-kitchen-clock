#include "agenda.h"

#include <string.h>

typedef struct {
    unsigned int year;
    unsigned int month;
    unsigned int day;
} agenda_date_t;

typedef struct {
    agenda_date_t date;
    agenda_event_t event;
} agenda_line_t;

static unsigned int days_in_month(agenda_date_t date)
{
    static const unsigned int days[] = {31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U};
    const bool leap = date.year % 4U == 0U && (date.year % 100U != 0U || date.year % 400U == 0U);
    return (date.month == 2U && leap) ? 29U : days[date.month - 1U];
}

static bool valid_date(agenda_date_t date)
{
    return date.year >= 2000U && date.year <= 9999U && date.month >= 1U &&
           date.month <= 12U && date.day >= 1U && date.day <= days_in_month(date);
}

static bool parse_decimal(const char *text, size_t count, unsigned int *number)
{
    unsigned int value = 0U;
    for (size_t i = 0U; i < count; i++) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        value = value * 10U + (unsigned int)(text[i] - '0');
    }
    *number = value;
    return true;
}

static bool parse_header(const char *line, agenda_line_t *parsed)
{
    if (line[4] != '-' || line[7] != '-' || line[10] != ' ' || line[13] != ':' ||
        memcmp(&line[16], " | ", 3U) != 0) {
        return false;
    }
    return parse_decimal(line, 4U, &parsed->date.year) &&
           parse_decimal(&line[5], 2U, &parsed->date.month) &&
           parse_decimal(&line[8], 2U, &parsed->date.day) &&
           parse_decimal(&line[11], 2U, &parsed->event.hour) &&
           parse_decimal(&line[14], 2U, &parsed->event.minute) &&
           valid_date(parsed->date) && parsed->event.hour < 24U && parsed->event.minute < 60U;
}

static bool parse_line(const char **text, agenda_line_t *parsed)
{
    const char *line = *text;
    const char *end = strchr(line, '\n');
    size_t length = end != NULL ? (size_t)(end - line) : strlen(line);
    *text = end != NULL ? end + 1 : line + length;
    if (length > 0U && line[length - 1U] == '\r') {
        length--;
    }
    if (length < 20U || length >= 19U + AGENDA_TITLE_CAPACITY || !parse_header(line, parsed)) {
        return false;
    }

    const size_t title_length = length - 19U;
    for (size_t i = 0U; i < title_length; i++) {
        const unsigned char ch = (unsigned char)line[19U + i];
        if (ch < 0x20U || ch > 0x7EU) {
            return false;
        }
    }
    memcpy(parsed->event.title, &line[19], title_length);
    parsed->event.title[title_length] = '\0';
    return true;
}

bool agenda_validate(const char *text)
{
    if (text == NULL || strlen(text) >= AGENDA_TEXT_CAPACITY) {
        return false;
    }

    size_t count = 0U;
    while (*text != '\0') {
        agenda_line_t line = {0};
        if (++count > AGENDA_MAX_ENTRIES || !parse_line(&text, &line)) {
            return false;
        }
    }
    return true;
}

static unsigned int date_key(agenda_date_t date)
{
    return date.year * 10000U + date.month * 100U + date.day;
}

static unsigned int tomorrow_key(agenda_date_t date)
{
    if (date.day == days_in_month(date)) {
        date.day = 1U;
        if (++date.month > 12U) {
            date.month = 1U;
            date.year++;
        }
    } else {
        date.day++;
    }
    return date_key(date);
}

static void insert_event(agenda_event_t events[2], size_t *count, const agenda_event_t *candidate)
{
    if (*count == 0U) {
        events[0] = *candidate;
        *count = 1U;
    } else if (candidate->minutes_until < events[0].minutes_until) {
        events[1] = events[0];
        events[0] = *candidate;
        *count = 2U;
    } else if (*count == 1U || candidate->minutes_until < events[1].minutes_until) {
        events[1] = *candidate;
        *count = 2U;
    }
}

static bool read_current_date(const struct tm *now, agenda_date_t *today)
{
    if (now == NULL || now->tm_year < 100 || now->tm_year > 8099 ||
        now->tm_mon < 0 || now->tm_mon > 11 || now->tm_mday < 1 ||
        now->tm_hour < 0 || now->tm_hour > 23 || now->tm_min < 0 || now->tm_min > 59) {
        return false;
    }
    *today = (agenda_date_t){
        (unsigned int)(now->tm_year + 1900), (unsigned int)(now->tm_mon + 1), (unsigned int)now->tm_mday,
    };
    return valid_date(*today);
}

size_t agenda_upcoming(const char *text, const struct tm *now, agenda_event_t events[2])
{
    agenda_date_t today;
    if (text == NULL || events == NULL || !read_current_date(now, &today)) {
        return 0U;
    }

    const unsigned int today_key = date_key(today);
    const unsigned int next_key = tomorrow_key(today);
    const unsigned int current_minute = (unsigned int)(now->tm_hour * 60 + now->tm_min);
    size_t count = 0U;
    for (size_t i = 0U; i < AGENDA_MAX_ENTRIES && *text != '\0'; i++) {
        agenda_line_t line = {0};
        if (!parse_line(&text, &line)) {
            return 0U;
        }
        const unsigned int day = date_key(line.date);
        if (day == today_key || day == next_key) {
            const unsigned int target = line.event.hour * 60U + line.event.minute +
                                        (day == today_key ? 0U : 1440U);
            if (target >= current_minute) {
                line.event.minutes_until = target - current_minute;
                insert_event(events, &count, &line.event);
            }
        }
    }
    return count;
}
