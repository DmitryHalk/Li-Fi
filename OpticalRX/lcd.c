#include "lcd.h"
#include <string.h>
#include <avr/pgmspace.h>
#include <avr/io.h>
#include <util/delay.h>
#include <util/twi.h>

// LCD 1602. PCF8574: P0=RS, P1=RW, P2=E, P3=подсветка, P4..P7=данные.
static uint8_t address;

static bool wait_twi(uint8_t status) {
    // При отключённом экране не зависаем в ожидании ответа.
    for (uint16_t i = 0; i < 10000; i++) {
        if (TWCR & (1 << TWINT))
            return TW_STATUS == status;
    }
    return false;
}

static bool write_port(uint8_t value) {
    TWCR = (1 << TWINT) | (1 << TWEN) | (1 << TWSTA);
    bool ok = wait_twi(TW_START);
    if (ok) {
        TWDR = address << 1;
        TWCR = (1 << TWINT) | (1 << TWEN);
        ok = wait_twi(TW_MT_SLA_ACK);
    }
    if (ok) {
        TWDR = value;
        TWCR = (1 << TWINT) | (1 << TWEN);
        ok = wait_twi(TW_MT_DATA_ACK);
    }
    TWCR = (1 << TWINT) | (1 << TWEN) | (1 << TWSTO);
    _delay_us(30);
    return ok;
}

static void nibble(uint8_t value, uint8_t rs) {
    if (!address)
        return;
    uint8_t pins = (value & 0xF0) | 0x08 | rs;
    if (!write_port(pins) || !write_port(pins | 4) || !write_port(pins))
        address = 0;
}

static void lcd_byte(uint8_t value, uint8_t rs) {
    nibble(value, rs);
    nibble(value << 4, rs);
    _delay_us(50);
}

bool lcd_init(void) {
    TWSR = 0;
    TWBR = 72; // 100 кГц
    _delay_ms(50);
    address = 0x27;
    if (!write_port(8)) {
        address = 0x3F;
        if (!write_port(8)) {
            address = 0;
            return false;
        }
    }
    // Переход HD44780 в четырёхбитный режим.
    for (int i = 0; i < 3; i++) {
        nibble(0x30, 0);
        _delay_ms(5);
    }
    nibble(0x20, 0);
    lcd_byte(0x28, 0);
    lcd_byte(0x0C, 0);
    lcd_byte(0x06, 0);
    lcd_byte(0x01, 0);
    _delay_ms(2);
    lcd_show("RX ready");
    return address != 0;
}

#define SCROLL_MS 1800UL
#define WIDTH 16
#define SCREEN (2 * WIDTH)
// Храним только две строки экрана. Исходный UTF-8 остаётся в main.c.
static const char *message;
static const uint8_t *cursor;
static const char *tail;
static char window[SCREEN];
static uint8_t step;
static uint32_t next_step;

static char next_char(void) {
    static const char latin[32][4] PROGMEM = {
        "A", "B", "V", "G", "D", "E",  "ZH", "Z",  "I",  "Y",   "K", "L", "M", "N", "O",  "P",
        "R", "S", "T", "U", "F", "KH", "TS", "CH", "SH", "SCH", "'", "Y", "'", "E", "YU", "YA"};
    if (!tail && !*cursor)
        return ' ';
    if (!tail) {
        uint8_t c = *cursor++;
        if ((c == 0xD0 || c == 0xD1) && (*cursor & 0xC0) == 0x80) {
            int code = ((c & 31) << 6) | (*cursor++ & 63);
            if (code == 0x401 || code == 0x451)
                return 'E';
            if (code < 0x410 || code > 0x44F)
                return '?';
            tail = latin[(code - 0x410) % 32];
        } else if (c >= 128) {
            while ((*cursor & 0xC0) == 0x80)
                cursor++;
            return '?';
        } else
            return c < 32 ? ' ' : c;
    }
    char result = pgm_read_byte(tail++);
    if (!pgm_read_byte(tail))
        tail = NULL;
    return result;
}

static bool scrolling;
void lcd_show(const char *text) {
    if (!address)
        return;
    message = text;
    cursor = (const uint8_t *)text;
    tail = NULL;
    for (uint8_t i = 0; i < SCREEN; i++)
        window[i] = next_char();
    scrolling = tail || *cursor;
    step = 0;
}

// На каждую строку приходится одна команда позиционирования и 16 символов.
// Между записями приёмник успевает обработать накопившиеся отсчёты.
void lcd_tick(uint32_t now) {
    if (!address)
        return;
    if (step == SCREEN + 2) {
        if (!scrolling || (int32_t)(now - next_step) < 0)
            return;
        if (!tail && !*cursor)
            lcd_show(message);
        else {
            memcpy(window, window + WIDTH, WIDTH);
            for (uint8_t i = WIDTH; i < SCREEN; i++)
                window[i] = next_char();
        }
        step = 0;
    }
    if (step && (int32_t)(now - next_step) < 0)
        return;
    if (step == 0 || step == WIDTH + 1) {
        lcd_byte(step == 0 ? 0x80 : 0xC0, 0);
    } else {
        uint8_t index = step - (step <= WIDTH ? 1 : 2);
        lcd_byte(window[index], 1);
    }
    step++;
    next_step = now + (step == SCREEN + 2 ? SCROLL_MS : 3);
}
