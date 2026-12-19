#ifndef BOARD_H
#define BOARD_H
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <avr/interrupt.h>
#include <util/atomic.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>

#if F_CPU != 16000000UL
#error "Select Uno R3, 16 MHz"
#endif

#define MAX_BYTES 128
#define STREAM_MAX 1024
#define CHUNK 64
#define FRAME_MARKER 0xAAA6
#define BYTE_MARKER 0xAAAC
#define PREAMBLE_BITS 48
#define WORD_BITS 13
#define MARKER_BITS 16

// Timer1 работает на частоте 2 МГц. Один бит длится в среднем 333,33 мкс.
#define BIT_RATE 3000UL
#define BIT_TICKS (F_CPU / 8 / BIT_RATE)
#define SAMPLE_TICKS (BIT_TICKS / 2)

static volatile uint32_t ticks;

ISR(TIMER0_COMPA_vect) {
    ticks++;
}

static uint32_t time_ms(void) {
    uint32_t t;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        t = ticks;
    }
    return t;
}

static void init_board(void) {
    // Timer0 для миллисекунд, Timer1 для модуляции или выборки АЦП.
    TCCR0A = (1 << WGM01);
    OCR0A = 249;
    TIMSK0 = (1 << OCIE0A);
    TCCR0B = (1 << CS01) | (1 << CS00);

    // UART 115200, 8 бит, один стоп-бит, без контроля чётности.
    UCSR0A = (1 << U2X0);
    UBRR0 = 16;
    UCSR0B = (1 << RXEN0) | (1 << TXEN0);
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    sei();
}

static void uart_print(const char *s) {
    while (*s) {
        while (!(UCSR0A & (1 << UDRE0))) {
        }
        UDR0 = *s++;
    }
}

// Постоянные строки оставляем во Flash.
static void print_flash(const char *p) {
    char c;
    while ((c = pgm_read_byte(p++))) {
        while (!(UCSR0A & (1 << UDRE0))) {
        }
        UDR0 = c;
    }
}
#define PRINT(s) print_flash(PSTR(s))

#include "crc.h"

static void number(uint32_t n) {
    char buf[11];
    uart_print(ultoa(n, buf, 10));
}
#endif
