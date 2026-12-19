#ifndef LCD_H
#define LCD_H
#include <stdbool.h>
bool lcd_init(void);
void lcd_show(const char *text);
#endif
