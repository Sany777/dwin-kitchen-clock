#include "ota_upload.h"
#include "dwin_config.h"
#include "esp_ota_ops.h"

#include <assert.h>
#include <stdbool.h>
#include <string.h>

static const char image[] = {1, 0, 2, 3, 4, 0, 5};
static const esp_partition_t target = {.size = sizeof(image)};
static struct {
    size_t limit;
    size_t received;
    size_t written;
    size_t writes;
    size_t begins;
    size_t aborts;
    size_t ends;
    size_t selections;
    bool active;
    bool partition_missing;
    bool begin_fails;
    bool write_fails;
    bool end_fails;
    bool select_fails;
} fake;

const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *start)
{
    assert(start == NULL);
    return fake.partition_missing ? NULL : &target;
}

esp_err_t esp_ota_begin(const esp_partition_t *partition, size_t image_size, esp_ota_handle_t *handle)
{
    assert(partition == &target && image_size == sizeof(image) && !fake.active);
    fake.begins++;
    if (fake.begin_fails) {
        return ESP_FAIL;
    }
    *handle = 1U;
    fake.active = true;
    return ESP_OK;
}

esp_err_t esp_ota_write(esp_ota_handle_t handle, const void *data, size_t size)
{
    assert(handle == 1U && fake.active);
    assert(size <= sizeof(image) - fake.written);
    assert(memcmp(data, image + fake.written, size) == 0);
    fake.writes++;
    if (fake.write_fails) {
        return ESP_FAIL;
    }
    fake.written += size;
    return ESP_OK;
}

esp_err_t esp_ota_end(esp_ota_handle_t handle)
{
    assert(handle == 1U && fake.active && fake.written == sizeof(image));
    fake.active = false;
    fake.ends++;
    return fake.end_fails ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_ota_abort(esp_ota_handle_t handle)
{
    assert(handle == 1U && fake.active);
    fake.active = false;
    fake.aborts++;
    return ESP_OK;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *partition)
{
    assert(partition == &target && fake.ends == 1U && !fake.active);
    fake.selections++;
    return fake.select_fails ? ESP_FAIL : ESP_OK;
}

static int read_fragment(void *context, char *output, size_t length)
{
    assert(context == &fake && length != 0U && length <= 3U);
    if (fake.received == fake.limit) {
        return 0;
    }
    *output = image[fake.received++];
    return 1;
}

static esp_err_t upload(void)
{
    char chunk[3];
    return ota_upload_image(read_fragment, &fake, sizeof(image), chunk, sizeof(chunk));
}

int main(void)
{
    char chunk[3];
    assert(ota_upload_image(read_fragment, &fake, 0U, chunk, sizeof(chunk)) == ESP_ERR_INVALID_ARG);
    assert(ota_upload_image(read_fragment, &fake, MAX_OTA_SIZE + 1U, chunk, sizeof(chunk)) == ESP_ERR_INVALID_SIZE);
    assert(ota_upload_image(read_fragment, &fake, sizeof(image) + 1U, chunk, sizeof(chunk)) == ESP_ERR_INVALID_SIZE);
    assert(fake.begins == 0U);

    fake.partition_missing = true;
    assert(upload() == ESP_ERR_NOT_FOUND && fake.begins == 0U);
    fake.partition_missing = false;
    fake.begin_fails = true;
    assert(upload() == ESP_FAIL && fake.begins == 1U && fake.aborts == 0U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = 4U;
    assert(upload() == ESP_ERR_TIMEOUT);
    assert(fake.written == 3U && fake.aborts == 1U && fake.ends == 0U && fake.selections == 0U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    fake.write_fails = true;
    assert(upload() == ESP_FAIL && fake.aborts == 1U && fake.selections == 0U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    fake.end_fails = true;
    assert(upload() == ESP_FAIL && fake.ends == 1U && fake.aborts == 0U && fake.selections == 0U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    fake.select_fails = true;
    assert(upload() == ESP_FAIL && fake.ends == 1U && fake.aborts == 0U && fake.selections == 1U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    assert(upload() == ESP_OK);
    assert(fake.writes == 3U && fake.ends == 1U && fake.selections == 1U && fake.aborts == 0U);
    return 0;
}
