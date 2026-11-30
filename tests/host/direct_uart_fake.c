#include "dwin_uart_tx.h"
#include "dwin_uart_phy.h"

void dwin_uart_tx_begin(void)
{
}

void dwin_uart_tx_end(void)
{
}

int dwin_uart_write(const void *data, size_t length)
{
    return dwin_uart_write_physical(data, length);
}
