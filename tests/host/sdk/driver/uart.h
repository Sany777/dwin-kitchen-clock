#pragma once

#include <stddef.h>

int
uart_write_bytes(int port, const void *data, size_t size);
