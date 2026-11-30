#pragma once

#include "http_body.h"

typedef enum {
    DWIN_BOOT_SENT,
    DWIN_BOOT_INVALID_BODY,
    DWIN_BOOT_WRITE_FAILED,
} dwin_boot_result_t;

dwin_boot_result_t dwin_boot_upload(http_body_reader_t read, void *context, size_t length,
                                    char *buffer, size_t capacity);
