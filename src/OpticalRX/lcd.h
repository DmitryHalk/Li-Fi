#ifndef LCD_H
#define LCD_H
#include <stdbool.h>
#include <stdint.h>
void lcd_tick(uint32_t now);
bool lcd_init(void);
void lcd_show(const char *text);
#endif
