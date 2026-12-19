#include "board.h"
#include "hamming.h"
#include <string.h>

#define INITIAL_TEXT "Привет, ИТМО!"
_Static_assert(sizeof(INITIAL_TEXT) > 1 && sizeof(INITIAL_TEXT) <= MAX_BYTES + 1,
               "Text must be 1..128 bytes in UTF-8");

#define LASER PB0  // D8 — вход ключа, HIGH включает излучатель
// Буфер кадра изменяется только при остановленном Timer1.
static uint16_t words[MAX_BYTES + 3];
static volatile uint8_t word_count;
static volatile bool sending;
static volatile uint8_t warmup, index_word, bit_no;

static void prepare(const char *message, uint8_t len) {
    uint16_t crc = crc16_update(0xffff, len);
    words[0] = encode_byte(len);
    for (uint8_t i = 0; i < len; i++) {
        uint8_t b = message[i];
        words[i + 1] = encode_byte(b);
        crc = crc16_update(crc, b);
    }
    words[len + 1] = encode_byte(crc >> 8);
    words[len + 2] = encode_byte(crc & 255);
    word_count = len + 3;
}

static void stop_output(void) {
    TIMSK1 = 0;
    TCCR1B = 0;
    PORTB &= ~(1 << LASER);
    sending = false;
}

// За три периода Timer1 набирает ровно 2000 тактов (666, 667, 667).
static volatile uint8_t phase_timer;
ISR(TIMER1_COMPA_vect) {
    if (++phase_timer == 3)
        phase_timer = 0;
    OCR1A = BIT_TICKS - 1 + (phase_timer != 0);
    bool light;
    if (warmup) {
        light = (warmup & 1) == 0;
        warmup--;
    } else if (index_word < word_count) {
        // 16 бит синхронизации, затем 13 бит расширенного Хэмминга.
        uint16_t marker = index_word == 0 ? FRAME_MARKER : BYTE_MARKER;
        if (bit_no < MARKER_BITS)
            light = (marker >> (15 - bit_no)) & 1;
        else
            light = (words[index_word] >> (bit_no - MARKER_BITS)) & 1;
        if (++bit_no == MARKER_BITS + WORD_BITS) {
            bit_no = 0;
            index_word++;
        }
    } else {
        stop_output();
        return;
    }
    if (light)
        PORTB |= (1 << LASER);
    else
        PORTB &= ~(1 << LASER);
}

static void start_frame(void) {
    warmup = PREAMBLE_BITS;
    bit_no = index_word = 0;
    TCCR1A = 0;
    TCNT1 = 0;
    phase_timer = 0;
    OCR1A = BIT_TICKS - 1;
    TIFR1 = (1 << OCF1A);
    sending = true;
    TIMSK1 = (1 << OCIE1A);
    TCCR1B = (1 << WGM12) | (1 << CS11);
}

int main(void) {
    DDRB |= (1 << LASER);
    init_board();
    prepare(INITIAL_TEXT, sizeof(INITIAL_TEXT) - 1);
    PRINT("TX 3000 bit/s, S = send\r\n");
    while (1) {
        if ((UCSR0A & (1 << RXC0)) && UDR0 == 'S' && !sending)
            start_frame();
    }
}
