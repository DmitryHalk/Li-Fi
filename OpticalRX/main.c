#include "board.h"
#include <util/delay.h>

static bool light(void) {
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {}
    return ADC < 400;
}

int main(void) {
    init_board();
    ADMUX = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
    uart_print("RX 500 bit/s\r\n");
    while (1) {
        while (!light()) {}
        _delay_us(2800);
        uint8_t value = 0;
        for (uint8_t i = 0; i < 8; ++i) {
            if (light())
                value |= 1 << i;
            _delay_us(1880);
        }
        while (!(UCSR0A & (1 << UDRE0))) {}
        UDR0 = value;
    }
}
