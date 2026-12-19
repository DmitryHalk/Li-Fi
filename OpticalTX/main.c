#include "board.h"
#include <util/delay.h>

static void send_bit(bool on) {
    if (on)
        PORTB |= (1 << PB0);
    else
        PORTB &= ~(1 << PB0);
    _delay_ms(2);
}

int main(void) {
    DDRB |= (1 << PB0);
    init_board();
    uart_print("TX 500 bit/s, S = OK\r\n");
    while (1) {
        if (!(UCSR0A & (1 << RXC0)) || UDR0 != 'S')
            continue;
        for (const char *p = "OK\r\n"; *p; ++p) {
            send_bit(true);
            for (uint8_t i = 0; i < 8; ++i)
                send_bit((*p >> i) & 1);
            send_bit(false);
        }
    }
}
