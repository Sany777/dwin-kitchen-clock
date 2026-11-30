#pragma once 

#include "dwin_commands.h"
#include "dwin_common.h"
#include <stdarg.h>
#include <time.h>

#define KEY_GET_CLOCK (155)

#define INDEX_IDENTIF_DATA_IN_RX    (1)
#define INDEX_START_DATA_IN_RX      (2)
#define INDEX_IDENTIF_CHAR_IN_RX    (3)

#define cancel_text_box() dwin_send_hello()

#include "dwin_uart_tx.h"
void dwin_clock_get();
bool dwin_init_update(void);
int dwin_send_hello();
int dwin_print_end();
int dwin_clear_screen();

void dwin_sound_buzzer(const uint8_t loud);
void dwin_set_brightness(const uint8_t brightness);
bool dwin_set_picture(const uint8_t picture_id);
bool dwin_set_picture_if_changed(uint8_t *last_picture, uint8_t picture_id);
void dwin_set_cursor(uint16_t row, uint16_t column, const uint16_t text_color, size_t font);
bool dwin_save_picture(uint8_t pic);
void dwin_set_color(const uint16_t foreground, const uint16_t background);
void dwin_set_cursor_absolute(uint16_t row, uint16_t column, const uint16_t text_color, const uint8_t font);
int dwin_vprintf_at(uint16_t row, uint16_t column, uint16_t color, uint8_t font,
                    const char *format, va_list args);
void dwin_clock_set(const struct tm *tmptr);
void dwin_fill_area(const uint16_t x_s, const uint16_t y_s, const uint16_t color);
void dwin_clock_on(const uint16_t row, const uint16_t column, const uint16_t text_color, const uint8_t font);
void dwin_clock_off(void);
