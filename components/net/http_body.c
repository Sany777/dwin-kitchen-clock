#include "http_body.h"

#include <string.h>

bool http_read_binary_body(http_body_reader_t read, void *context, size_t body_length,
                         char *output, size_t capacity)
{
    if (read == NULL || output == NULL || body_length > capacity) {
        return false;
    }

    size_t received = 0U;
    while (received < body_length) {
        const size_t remaining = body_length - received;
        const int count = read(context, output + received, remaining);
        if (count <= 0 || (size_t)count > remaining) {
            return false;
        }
        received += (size_t)count;
    }
    return true;
}

bool http_read_text_body(http_body_reader_t read, void *context, size_t body_length,
                         char *output, size_t capacity)
{
    if (body_length >= capacity || !http_read_binary_body(read, context, body_length, output, capacity)) {
        return false;
    }
    output[body_length] = '\0';
    return memchr(output, '\0', body_length) == NULL;
}
