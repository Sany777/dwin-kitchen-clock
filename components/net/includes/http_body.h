#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef int (*http_body_reader_t)(void *context, char *output, size_t length);

bool http_read_binary_body(http_body_reader_t read, void *context, size_t body_length,
                           char *output, size_t capacity);
bool http_read_text_body(http_body_reader_t read, void *context, size_t body_length,
                         char *output, size_t capacity);
