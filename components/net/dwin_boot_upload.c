#include "dwin_boot_upload.h"
#include "dwin_drivers.h"

dwin_boot_result_t dwin_boot_upload(http_body_reader_t read, void *context, size_t length,
                                    char *buffer, size_t capacity)
{
    if (length == 0U || !http_read_binary_body(read, context, length, buffer, capacity)) {
        return DWIN_BOOT_INVALID_BODY;
    }

    const size_t chunk_capacity = 200U;
    dwin_uart_tx_begin();
    bool sent = dwin_init_update();
    if (sent) {
        vTaskDelay(3000);
    }
    for (size_t offset = 0U; sent && offset < length;) {
        const size_t remaining = length - offset;
        const size_t chunk = remaining < chunk_capacity ? remaining : chunk_capacity;
        sent = dwin_uart_write(buffer + offset, chunk) == (int)chunk;
        offset += chunk;
    }
    dwin_uart_tx_end();
    return sent ? DWIN_BOOT_SENT : DWIN_BOOT_WRITE_FAILED;
}
