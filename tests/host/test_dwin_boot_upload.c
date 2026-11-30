#include "dwin_boot_upload.h"
#include "dwin_drivers.h"

#include <assert.h>
#include <string.h>

static char image[405];
static struct {
    size_t limit;
    size_t received;
    size_t written;
    size_t writes;
    size_t sessions;
    bool active;
    bool init_fails;
    bool short_write;
} fake;

void dwin_uart_tx_begin(void)
{
    assert(!fake.active && fake.received == sizeof(image));
    fake.active = true;
    fake.sessions++;
}

void dwin_uart_tx_end(void)
{
    assert(fake.active);
    fake.active = false;
}

bool dwin_init_update(void)
{
    assert(fake.active);
    return !fake.init_fails;
}

void vTaskDelay(TickType_t ticks)
{
    assert(fake.active && !fake.init_fails && ticks == 3000U);
}

int dwin_uart_write(const void *data, size_t length)
{
    assert(fake.active && !fake.init_fails);
    assert(length == (fake.writes < 2U ? 200U : 5U));
    assert(memcmp(data, image + fake.written, length) == 0);
    fake.writes++;
    if (fake.short_write) {
        return (int)length - 1;
    }
    fake.written += length;
    return (int)length;
}

static int read_fragment(void *context, char *output, size_t length)
{
    assert(context == &fake && !fake.active);
    const size_t available = fake.limit - fake.received;
    const size_t bytes = (length < available ? length : available);
    const size_t chunk = bytes < 53U ? bytes : 53U;
    memcpy(output, image + fake.received, chunk);
    fake.received += chunk;
    return (int)chunk;
}

int main(void)
{
    char buffer[sizeof(image)];
    image[201] = 42;
    assert(dwin_boot_upload(read_fragment, &fake, 0U, buffer, sizeof(buffer)) == DWIN_BOOT_INVALID_BODY);
    assert(dwin_boot_upload(read_fragment, &fake, sizeof(image) + 1U, buffer, sizeof(buffer)) == DWIN_BOOT_INVALID_BODY);
    fake.limit = sizeof(image) - 1U;
    assert(dwin_boot_upload(read_fragment, &fake, sizeof(image), buffer, sizeof(buffer)) == DWIN_BOOT_INVALID_BODY);
    assert(fake.sessions == 0U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    fake.init_fails = true;
    assert(dwin_boot_upload(read_fragment, &fake, sizeof(image), buffer, sizeof(buffer)) == DWIN_BOOT_WRITE_FAILED);
    assert(fake.sessions == 1U && !fake.active && fake.writes == 0U);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    fake.short_write = true;
    assert(dwin_boot_upload(read_fragment, &fake, sizeof(image), buffer, sizeof(buffer)) == DWIN_BOOT_WRITE_FAILED);
    assert(fake.writes == 1U && !fake.active);

    memset(&fake, 0, sizeof(fake));
    fake.limit = sizeof(image);
    assert(dwin_boot_upload(read_fragment, &fake, sizeof(image), buffer, sizeof(buffer)) == DWIN_BOOT_SENT);
    assert(fake.writes == 3U && fake.written == sizeof(image) && !fake.active);
    return 0;
}
