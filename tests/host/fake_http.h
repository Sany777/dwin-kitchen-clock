#pragma once

#include "esp_err.h"

extern const char *fake_http_response;
extern esp_err_t fake_http_result;
extern int fake_http_status;
extern unsigned int fake_http_cleanups;
extern void (*fake_http_between_chunks)(void);
extern const char *(*fake_http_response_for_url)(const char *url);
