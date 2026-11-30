#include "dwin_memory.h"
#include "nvs.h"

static esp_err_t write_string(nvs_handle_t handle, const char *key, const char *value, size_t capacity)
{
    if (strnlen(value, capacity) == capacity) {
        return ESP_ERR_INVALID_ARG;
    }
    return nvs_set_str(handle, key, value);
}

static esp_err_t read_string(nvs_handle_t handle, const char *key, char *value, size_t capacity)
{
    char buffer[(SIZE_BUF > SIZE_PWD) ? SIZE_BUF : SIZE_PWD];
    size_t length = capacity;
    const esp_err_t result = nvs_get_str(handle, key, buffer, &length);
    if (result != ESP_OK) {
        return result;
    }
    if (length == 0U || length > capacity || buffer[length - 1U] != '\0') {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }

    memset(value, 0, capacity);
    memcpy(value, buffer, length);
    return ESP_OK;
}

static esp_err_t read_blob(nvs_handle_t handle, const char *key, void *value, size_t capacity)
{
    uint8_t buffer[(SIZE_NOTIFICATION > COLOR_INTERFACE_NUMBER) ? SIZE_NOTIFICATION : COLOR_INTERFACE_NUMBER];
    size_t length = capacity;
    const esp_err_t result = nvs_get_blob(handle, key, buffer, &length);
    if (result != ESP_OK) {
        return result;
    }
    if (length != capacity) {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }

    memcpy(value, buffer, length);
    return ESP_OK;
}

static esp_err_t write_setting(nvs_handle_t handle, const dwin_data_t *data, data_identification_t setting)
{
    switch (setting) {
    case DATA_PWD:
        return write_string(handle, "password", data->pwd_wifi, sizeof(data->pwd_wifi));
    case DATA_API:
        return write_string(handle, "api", data->buf_api, SIZE_API + 1U);
    case DATA_CITY:
        return write_string(handle, "city", data->city_name, sizeof(data->city_name));
    case DATA_SSID:
        return write_string(handle, "ssid", data->ssid_name, sizeof(data->ssid_name));
    case DATA_FLAGS:
        return nvs_set_u32(handle, "flag", (uint32_t)xEventGroupGetBits(dwin_event_group));
    case DATA_COLOR:
        return nvs_set_blob(handle, "color", data->colors_interface, sizeof(data->colors_interface));
    case DATA_NOTIF:
        return nvs_set_blob(handle, "notif", data->notif_data, sizeof(data->notif_data));
    default:
        return ESP_ERR_INVALID_ARG;
    }
}

static esp_err_t read_setting(nvs_handle_t handle, dwin_data_t *data, data_identification_t setting)
{
    switch (setting) {
    case DATA_PWD:
        return read_string(handle, "password", data->pwd_wifi, sizeof(data->pwd_wifi));
    case DATA_API:
        return read_string(handle, "api", data->buf_api, SIZE_API + 1U);
    case DATA_CITY:
        return read_string(handle, "city", data->city_name, sizeof(data->city_name));
    case DATA_SSID:
        return read_string(handle, "ssid", data->ssid_name, sizeof(data->ssid_name));
    case DATA_FLAGS: {
        uint32_t flags = 0;
        const esp_err_t result = nvs_get_u32(handle, "flag", &flags);
        if (result == ESP_OK) {
            xEventGroupSetBits(dwin_event_group, (EventBits_t)(flags & STORED_FLAGS));
        }
        return result;
    }
    case DATA_COLOR:
        return read_blob(handle, "color", data->colors_interface, sizeof(data->colors_interface));
    case DATA_NOTIF:
        return read_blob(handle, "notif", data->notif_data, sizeof(data->notif_data));
    default:
        return ESP_ERR_INVALID_ARG;
    }
}

static void report_read_result(esp_err_t result)
{
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW("DWIN", "Could not read NVS setting: %s", esp_err_to_name(result));
    }
}

void dwin_memory_write(const dwin_data_t *data, data_identification_t setting)
{
    if (data == NULL && setting != DATA_FLAGS) {
        return;
    }

    nvs_handle_t handle;
    esp_err_t result = nvs_open("nvs", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = write_setting(handle, data, setting);
        if (result == ESP_OK) {
            result = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    DWIN_SHOW_ERR(result);
}

void dwin_memory_read(dwin_data_t *data, data_identification_t setting)
{
    if (data == NULL && setting != DATA_FLAGS) {
        return;
    }

    nvs_handle_t handle;
    esp_err_t result = nvs_open("nvs", NVS_READONLY, &handle);
    if (result == ESP_OK) {
        result = read_setting(handle, data, setting);
        nvs_close(handle);
    }
    report_read_result(result);
}

static esp_err_t read_agenda(nvs_handle_t handle, char *text)
{
    char buffer[AGENDA_TEXT_CAPACITY];
    size_t length = sizeof(buffer);
    const esp_err_t result = nvs_get_str(handle, "agenda", buffer, &length);
    if (result != ESP_OK) {
        return result;
    }
    if (length == 0U || length > sizeof(buffer) || buffer[length - 1U] != '\0' ||
        !agenda_validate(buffer)) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(text, buffer, length);
    return ESP_OK;
}

static esp_err_t persist_string(const char *key, const char *value)
{
    nvs_handle_t handle;
    esp_err_t result = nvs_open("nvs", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_str(handle, key, value);
        if (result == ESP_OK) {
            result = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    return result;
}

esp_err_t dwin_memory_save_agenda(const char *text)
{
    return agenda_validate(text) ? persist_string("agenda", text) : ESP_ERR_INVALID_ARG;
}

esp_err_t dwin_memory_clear_credential(data_identification_t setting)
{
    switch (setting) {
    case DATA_PWD:
        return persist_string("password", "");
    case DATA_API:
        return persist_string("api", "");
    default:
        return ESP_ERR_INVALID_ARG;
    }
}

void dwin_memory_read_all(dwin_data_t *data)
{
    if (data == NULL) {
        return;
    }

    nvs_handle_t handle;
    const esp_err_t result = nvs_open("nvs", NVS_READONLY, &handle);
    if (result != ESP_OK) {
        report_read_result(result);
        return;
    }

    static const data_identification_t settings[] = {
        DATA_PWD, DATA_API, DATA_COLOR, DATA_CITY, DATA_SSID, DATA_NOTIF, DATA_FLAGS,
    };
    for (size_t i = 0U; i < sizeof(settings) / sizeof(settings[0]); i++) {
        report_read_result(read_setting(handle, data, settings[i]));
    }
    report_read_result(read_agenda(handle, data->agenda_text));
    nvs_close(handle);
}

void dwin_memory_read_offset(int32_t *offset)
{
    if (offset == NULL) {
        return;
    }

    *offset = 0;
    nvs_handle_t handle;
    esp_err_t result = nvs_open("nvs", NVS_READONLY, &handle);
    if (result == ESP_OK) {
        int32_t saved_offset = 0;
        result = nvs_get_i32(handle, "offset", &saved_offset);
        if (result == ESP_OK) {
            *offset = saved_offset;
        }
        nvs_close(handle);
    }
    report_read_result(result);
}

void dwin_memory_write_offset(int32_t offset)
{
    nvs_handle_t handle;
    esp_err_t result = nvs_open("nvs", NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_i32(handle, "offset", offset);
        if (result == ESP_OK) {
            result = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    DWIN_SHOW_ERR(result);
}
