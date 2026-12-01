#include "fake_http.h"

#include "esp_crt_bundle.h"
#include "esp_http_client.h"

#include <assert.h>
#include <stddef.h>
#include <string.h>

static struct host_http_client {
    esp_http_client_config_t config;
    bool open;
    const char *response;
} connection;

const char *fake_http_response = "";
esp_err_t fake_http_result;
int fake_http_status = 200;
void (*fake_http_between_chunks)(void);
const char *(*fake_http_response_for_url)(const char *url);
unsigned int fake_http_cleanups;

esp_http_client_handle_t
esp_http_client_init(const esp_http_client_config_t *config)
{
    assert(!connection.open && config->method == HTTP_METHOD_GET);
    connection.config = *config;
    connection.response = fake_http_response_for_url != NULL
                              ? fake_http_response_for_url(config->url) : fake_http_response;
    connection.open   = true;
    return &connection;
}

esp_err_t
esp_http_client_perform(esp_http_client_handle_t client)
{
    assert(client == &connection && client->open);
    esp_http_client_event_t event = {.client = client, .user_data = client->config.user_data};
    if (fake_http_result == ESP_OK) {
        event.event_id            = HTTP_EVENT_ON_DATA;
        const size_t length       = strlen(client->response);
        const size_t first_length = length / 2;
        event.data                = (void *)client->response;
        event.data_len            = (int)first_length;
        assert(client->config.event_handler(&event) == ESP_OK);
        if (fake_http_between_chunks != NULL) {
            fake_http_between_chunks();
        }
        event.data     = (void *)(client->response + first_length);
        event.data_len = (int)(length - first_length);
        assert(client->config.event_handler(&event) == ESP_OK);
        event.event_id = HTTP_EVENT_ON_FINISH;
        assert(client->config.event_handler(&event) == ESP_OK);
    }
    event.event_id = HTTP_EVENT_DISCONNECTED;
    assert(client->config.event_handler(&event) == ESP_OK);
    return fake_http_result;
}

int
esp_http_client_get_status_code(esp_http_client_handle_t client)
{
    assert(client == &connection && client->open);
    return fake_http_status;
}

int64_t
esp_http_client_get_content_length(esp_http_client_handle_t client)
{
    assert(client == &connection && client->open);
    return (int64_t)strlen(client->response);
}

bool
esp_http_client_is_chunked_response(esp_http_client_handle_t client)
{
    assert(client == &connection && client->open);
    return false;
}

esp_err_t
esp_http_client_cleanup(esp_http_client_handle_t client)
{
    assert(client == &connection && client->open);
    client->open = false;
    fake_http_cleanups++;
    return ESP_OK;
}

esp_err_t
esp_crt_bundle_attach(void *config)
{
    (void)config;
    return ESP_OK;
}
