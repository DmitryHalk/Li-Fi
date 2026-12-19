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

static void init_board(void) {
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
#endif
