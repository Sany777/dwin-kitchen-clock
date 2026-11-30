#pragma once

#include "esp_err.h"
#include "http_body.h"

esp_err_t ota_upload_image(http_body_reader_t read, void *context, size_t image_size,
                           char *buffer, size_t capacity);
