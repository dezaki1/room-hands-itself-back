#pragma once
#include <stdint.h>
void ifx_draw_buffer(uint16_t *lcd_buf);
int ifx_print_to_buffer(int x, int y, const char *format, ...);
