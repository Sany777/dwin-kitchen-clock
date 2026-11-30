#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct host_http_client *esp_http_client_handle_t;
enum { HTTP_EVENT_ON_CONNECTED, HTTP_EVENT_ON_DATA, HTTP_EVENT_ON_FINISH, HTTP_EVENT_DISCONNECTED };
enum { HTTP_METHOD_GET, HTTP_AUTH_TYPE_NONE };

typedef struct {
    int event_id;
    esp_http_client_handle_t client;
    void *user_data;
    void *data;
    int data_len;
} esp_http_client_event_t;

typedef struct {
    const char *url;
    esp_err_t (*event_handler)(esp_http_client_event_t *);
    void *user_data;
    int method;
    int timeout_ms;
    int buffer_size;
    int auth_type;
    esp_err_t (*crt_bundle_attach)(void *);
} esp_http_client_config_t;

esp_http_client_handle_t
esp_http_client_init(const esp_http_client_config_t *config);
esp_err_t
esp_http_client_perform(esp_http_client_handle_t client);
int
esp_http_client_get_status_code(esp_http_client_handle_t client);
int64_t
esp_http_client_get_content_length(esp_http_client_handle_t client);
bool
esp_http_client_is_chunked_response(esp_http_client_handle_t client);
esp_err_t
esp_http_client_cleanup(esp_http_client_handle_t client);
