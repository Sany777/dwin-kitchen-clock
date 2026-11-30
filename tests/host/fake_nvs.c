#include "fake_nvs.h"
#include "nvs.h"

#include <assert.h>
#include <string.h>

static struct {
    const char *key;
    unsigned char data[512];
    size_t size;
} entries[] = {{"ssid", {0}, 0},  {"password", {0}, 0}, {"city", {0}, 0},   {"api", {0}, 0},  {"flag", {0}, 0},
               {"notif", {0}, 0}, {"color", {0}, 0},    {"offset", {0}, 0}, {"fxday", {0}, 0}, {"agenda", {0}, 0}};

bool fake_nvs_open_fails;
bool fake_nvs_write_fails;
bool fake_nvs_commit_fails;
unsigned int fake_nvs_readonly_opens;
unsigned int fake_nvs_commits;
unsigned int fake_nvs_open_handles;

static size_t
find_entry(const char *key)
{
    for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); i++) {
        if (strcmp(key, entries[i].key) == 0) {
            return i;
        }
    }
    assert(false);
    return 0;
}

esp_err_t
nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *handle)
{
    assert(strcmp(name, "nvs") == 0 && (mode == NVS_READWRITE || mode == NVS_READONLY));
    if (fake_nvs_open_fails) {
        return ESP_FAIL;
    }
    assert(fake_nvs_open_handles++ == 0);
    if (mode == NVS_READONLY) {
        fake_nvs_readonly_opens++;
    }
    *handle = 1;
    return ESP_OK;
}

void
nvs_close(nvs_handle_t handle)
{
    assert(handle == 1 && fake_nvs_open_handles == 1);
    fake_nvs_open_handles--;
}

esp_err_t
nvs_commit(nvs_handle_t handle)
{
    assert(handle == 1 && fake_nvs_open_handles == 1);
    fake_nvs_commits++;
    return fake_nvs_commit_fails ? ESP_FAIL : ESP_OK;
}

esp_err_t
nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length)
{
    assert(handle == 1 && fake_nvs_open_handles == 1);
    const size_t index = find_entry(key);
    if (fake_nvs_write_fails) {
        return ESP_FAIL;
    }
    assert(length <= sizeof(entries[index].data));
    memcpy(entries[index].data, value, length);
    entries[index].size = length;
    return ESP_OK;
}

esp_err_t
nvs_get_blob(nvs_handle_t handle, const char *key, void *value, size_t *length)
{
    assert(handle == 1 && fake_nvs_open_handles == 1);
    const size_t index = find_entry(key);
    if (entries[index].size == 0) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (*length < entries[index].size) {
        *length = entries[index].size;
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    *length = entries[index].size;
    memcpy(value, entries[index].data, *length);
    return ESP_OK;
}

esp_err_t
nvs_set_str(nvs_handle_t handle, const char *key, const char *value)
{
    return nvs_set_blob(handle, key, value, strlen(value) + 1);
}

esp_err_t
nvs_get_str(nvs_handle_t handle, const char *key, char *value, size_t *length)
{
    return nvs_get_blob(handle, key, value, length);
}

esp_err_t
nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value)
{
    return nvs_set_blob(handle, key, &value, sizeof(value));
}

esp_err_t
nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *value)
{
    size_t length = sizeof(*value);
    return nvs_get_blob(handle, key, value, &length);
}

esp_err_t
nvs_set_i32(nvs_handle_t handle, const char *key, int32_t value)
{
    return nvs_set_blob(handle, key, &value, sizeof(value));
}

esp_err_t
nvs_get_i32(nvs_handle_t handle, const char *key, int32_t *value)
{
    size_t length = sizeof(*value);
    return nvs_get_blob(handle, key, value, &length);
}
