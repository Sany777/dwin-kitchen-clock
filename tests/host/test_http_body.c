#include "http_body.h"
#include <assert.h>
#include <string.h>

typedef struct {
    const char *body;
    size_t cursor;
    size_t length;
    size_t calls;
    int terminal;
} reader_t;

static int read_fragment(void *context, char *output, size_t remaining)
{
    reader_t *reader = context;
    reader->calls++;
    if (reader->cursor == reader->length) {
        return reader->terminal;
    }
    assert(remaining > 0U);
    *output = reader->body[reader->cursor++];
    return 1;
}

int main(void)
{
    char output[5] = "keep";
    reader_t reader = {.body = "data", .length = 4U};
    assert(!http_read_text_body(read_fragment, &reader, 5U, output, sizeof(output)));
    assert(reader.calls == 0U && strcmp(output, "keep") == 0);
    assert(http_read_text_body(read_fragment, &reader, 4U, output, sizeof(output)));
    assert(reader.calls == 4U && strcmp(output, "data") == 0);

    assert(http_read_text_body(read_fragment, &reader, 0U, output, sizeof(output)));
    assert(reader.calls == 4U && output[0] == '\0');
    assert(!http_read_text_body(read_fragment, &reader, 1U, output, sizeof(output)));
    reader.terminal = -1;
    assert(!http_read_text_body(read_fragment, &reader, 1U, output, sizeof(output)));
    reader.terminal = 2;
    assert(!http_read_text_body(read_fragment, &reader, 1U, output, sizeof(output)));

    reader = (reader_t){.body = "a\0b", .length = 3U};
    assert(!http_read_text_body(read_fragment, &reader, 3U, output, sizeof(output)));
    return 0;
}
