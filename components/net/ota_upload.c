#include "ota_upload.h"
#include "dwin_config.h"
#include "esp_ota_ops.h"

esp_err_t ota_upload_image(http_body_reader_t read, void *context, size_t image_size,
                           char *buffer, size_t capacity)
{
    if (read == NULL || buffer == NULL || capacity == 0U || image_size == 0U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (image_size > MAX_OTA_SIZE) {
        return ESP_ERR_INVALID_SIZE;
    }

    const esp_partition_t *partition = esp_ota_get_next_update_partition(NULL);
    if (partition == NULL) {
        return ESP_ERR_NOT_FOUND;
    }
    if (image_size > partition->size) {
        return ESP_ERR_INVALID_SIZE;
    }

    esp_ota_handle_t handle;
    esp_err_t result = esp_ota_begin(partition, image_size, &handle);
    if (result != ESP_OK) {
        return result;
    }

    size_t remaining = image_size;
    while (remaining > 0U) {
        const size_t length = remaining < capacity ? remaining : capacity;
        if (!http_read_binary_body(read, context, length, buffer, capacity)) {
            result = ESP_ERR_TIMEOUT;
            break;
        }
        result = esp_ota_write(handle, buffer, length);
        if (result != ESP_OK) {
            break;
        }
        remaining -= length;
    }

    if (result != ESP_OK) {
        (void)esp_ota_abort(handle);
        return result;
    }

    /* esp_ota_end consumes the handle even when validation fails. */
    result = esp_ota_end(handle);
    if (result == ESP_OK) {
        result = esp_ota_set_boot_partition(partition);
    }
    return result;
}
