#include "dwin_drivers.h"
#include <stdio.h>

bool dwin_init_update(void)
{
    const uint8_t INIT_UPDATE[] = {
        FRAME_HEADER,
        COMMAND_INIT_UPDATE,
        FRAME_END,
    };
	return dwin_uart_write(INIT_UPDATE, sizeof(INIT_UPDATE)) == (int)sizeof(INIT_UPDATE);
}

int dwin_send_hello()
{
    const uint8_t HELLO_COMMAND[] = {
        FRAME_HEADER,
        0x00,
        FRAME_END
    };   
    return dwin_uart_write(HELLO_COMMAND, sizeof(HELLO_COMMAND));
}

  				
int dwin_print_end()
{
    const uint8_t END[] = { FRAME_END };
	return dwin_uart_write(END, sizeof(END));
}


int dwin_clear_screen()
{
    const uint8_t dwin_clear_screen[] = {
        FRAME_HEADER,
        COMMAND_CLEAR_SCREEN,
        FRAME_END
    };
    return dwin_uart_write(dwin_clear_screen, sizeof(dwin_clear_screen));
}				

void dwin_set_cursor(uint16_t row, uint16_t column, const uint16_t text_color, size_t font) 
{
	column = column * font * 8;
	row = row * font * 11;
    dwin_set_cursor_absolute(row, column, text_color, font);
}

void dwin_clock_get() 
{
    const uint8_t GET_TIME[] = {
        FRAME_HEADER, 
        COMMAND_GET_TIME, 
        FRAME_END
    };
    EventBits_t state_bits;
    for (uint8_t attempt = 0; attempt < 3; attempt++) {
        xEventGroupClearBits(dwin_event_group, BIT_DWIN_RTC_RECEIVED);
        xSemaphoreTake(dwin_display_mutex, portMAX_DELAY);
        const int written = dwin_uart_write(GET_TIME, sizeof(GET_TIME));
        xSemaphoreGive(dwin_display_mutex);
        if (written != sizeof(GET_TIME)) {
            continue;
        }
        state_bits = xEventGroupWaitBits(dwin_event_group, BIT_DWIN_RTC_RECEIVED, false,
                                         false, pdMS_TO_TICKS(1000));
        if (state_bits & BIT_DWIN_RTC_RECEIVED) {
            return;
        }
    }
    ESP_LOGW("DWIN", "No response to clock read; continuing without screen time sync");
}

void dwin_sound_buzzer(const uint8_t loud)
{
    const uint8_t full_command_buzzer[] = {
        FRAME_HEADER, 
        COMMAND_BUZZER, 
        loud, 
        FRAME_END
    };
    dwin_uart_write(full_command_buzzer, sizeof(full_command_buzzer));
}

bool dwin_set_picture(const uint8_t picture_id)
{
    if (picture_id >= END_LIST_PIC) {
        return false;
    }
    const uint8_t frame[] = {FRAME_HEADER, COMMAND_SET_PIC, picture_id, FRAME_END};
    return dwin_uart_write(frame, sizeof(frame)) == (int)sizeof(frame);
}

bool dwin_set_picture_if_changed(uint8_t *last_picture, uint8_t picture_id)
{
    if (*last_picture == picture_id || !dwin_set_picture(picture_id)) {
        return false;
    }
    *last_picture = picture_id;
    return true;
}

void dwin_set_brightness(const uint8_t brightness)
{
    if (brightness > 0U && brightness < 100U) {
        const uint8_t frame[] = {FRAME_HEADER, COMMAND_SET_BRIGHT, (brightness * 64U) / 100U, FRAME_END};
        dwin_uart_write(frame, sizeof(frame));
    } else {
        const uint8_t frame[] = {FRAME_HEADER, COMMAND_SET_BRIGHT, FRAME_END};
        dwin_uart_write(frame, sizeof(frame));
    }
}

enum { PRINT_HEADER_SIZE = 13 };

static void make_print_header(uint8_t output[PRINT_HEADER_SIZE], uint16_t row, uint16_t column,
                              uint16_t color, uint8_t font)
{
    const uint8_t header[] = {
        FRAME_HEADER, COMMAND_PRINT,
        (uint8_t)(column >> 8), (uint8_t)column,
        (uint8_t)(row >> 8), (uint8_t)row,
        0x00U, 0x81U, font, (uint8_t)(color >> 8), (uint8_t)color, 0xFFU, 0xFFU,
    };
    memcpy(output, header, sizeof(header));
}

void dwin_set_cursor_absolute(uint16_t row, uint16_t column, uint16_t text_color, uint8_t font)
{
    uint8_t header[PRINT_HEADER_SIZE];
    make_print_header(header, row, column, text_color, font);
    dwin_uart_write(header, sizeof(header));
}

int dwin_vprintf_at(uint16_t row, uint16_t column, uint16_t color, uint8_t font,
                    const char *format, va_list args)
{
    const uint8_t footer[] = {FRAME_END};
    uint8_t frame[PRINT_HEADER_SIZE + SIZE_SHOW_BUF + sizeof(footer)];
    char *const text = (char *)&frame[PRINT_HEADER_SIZE];
    if (vsnprintf(text, SIZE_SHOW_BUF, format, args) < 0) {
        return -1;
    }

    make_print_header(frame, row, column, color, font);
    const size_t text_end = PRINT_HEADER_SIZE + strlen(text);
    memcpy(&frame[text_end], footer, sizeof(footer));
    return dwin_uart_write(frame, text_end + sizeof(footer));
}

bool dwin_save_picture(uint8_t pic)
{
    const uint8_t save_command[] = {
        FRAME_HEADER, 
        COMMAND_PIC_SAVE,
        pic,
        FRAME_END
    };
    return dwin_uart_write(save_command, sizeof(save_command)) == (int)sizeof(save_command);
}

void dwin_set_color(const uint16_t foreground, const uint16_t background)
{
    const uint8_t dwin_set_color[] = {
        FRAME_HEADER,
        COMMAND_SET_COLOR,
        foreground/256,
        foreground%256,
        background/256,
        background%256,
        FRAME_END
    }; 
    dwin_uart_write(dwin_set_color, sizeof(dwin_set_color));
}

void dwin_clock_set(const struct tm *tmptr) 
{
    const uint8_t clock_send[] = {
        HEADER_SET_CLOCK,
        DEC_TO_HEX(tmptr->tm_year%100),
        DEC_TO_HEX(tmptr->tm_mon),
        DEC_TO_HEX(tmptr->tm_mday),
        DEC_TO_HEX(tmptr->tm_hour),
        DEC_TO_HEX(tmptr->tm_min),
        DEC_TO_HEX(tmptr->tm_sec),
        FRAME_END
    };
    dwin_uart_write(clock_send, sizeof(clock_send));
}

void dwin_fill_area(const uint16_t xs, 
                    const uint16_t ys, 
                    const uint16_t color)
{
    const uint8_t fill_area_command[] = {
        FRAME_HEADER,
        COMMAND_FILL,
        xs/256,
        xs%256,
        ys/256,
        ys%256,
        color/256,
        color%256,
        FRAME_END
    };
    dwin_uart_write(fill_area_command, sizeof(fill_area_command));
}


void dwin_clock_on(const uint16_t row, 
                    const  uint16_t column, 
                    const  uint16_t textColor, 
                    const  uint8_t font)
{
    const uint8_t clock_on_command[] = {
        FRAME_HEADER,
        CLOCK_ON_COMMAND,
        font,
        textColor/256,
        textColor%256,
        column/256,
        column%256, 
        row/256,
        row%256,
        FRAME_END
    };
    dwin_uart_write(clock_on_command, sizeof(clock_on_command));
}

void dwin_clock_off(void)
{
    const uint8_t clock_off_command[] = {
        FRAME_HEADER,
        CLOCK_OFF_COMMAND,
        FRAME_END
    };
    dwin_uart_write(clock_off_command, sizeof(clock_off_command));
}
