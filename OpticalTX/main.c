#include "board.h"
#include "hamming.h"
#include <string.h>

#define INITIAL_TEXT "Привет, ИТМО!"
_Static_assert(sizeof(INITIAL_TEXT) > 1 && sizeof(INITIAL_TEXT) <= MAX_BYTES + 1,
               "Text must be 1..128 bytes in UTF-8");

#define LASER PB0  // D8 — вход ключа, HIGH включает излучатель
#define BUTTON PD2 // D2 — необязательная кнопка на GND
#define PAUSE_MS 300
#define FAST_PAUSE_MS 100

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

static bool button_clicked(void) {
    static bool last = true, stable = true;
    static uint32_t changed;
    bool pressed = !(PIND & (1 << BUTTON));
    uint32_t now = time_ms();
    if (pressed != last) {
        last = pressed;
        changed = now;
    }
    if (pressed != stable && now - changed >= 30) {
        stable = pressed;
        return pressed;
    }
    return false;
}

// Управление серией. limit=0 означает непрерывный повтор.
static bool active, frame_started;
static uint8_t limit;
static uint16_t pause_ms;
static uint32_t sent, next_frame;

static void stop_series(void) {
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        stop_output();
    }
    active = false;
    frame_started = false;
}

static char saved[MAX_BYTES + 1] = INITIAL_TEXT;
static void start_series(uint8_t count, uint16_t pause) {
    prepare(saved, strlen(saved));
    sent = 0;
    limit = count;
    pause_ms = pause;
    next_frame = time_ms();
    active = true;
}

static void service_series(void) {
    if (!active)
        return;

    if (frame_started && !sending) {
        frame_started = false;
        next_frame = time_ms() + pause_ms;
        PRINT("Sent=");
        number(++sent);
        PRINT("\r\n");
        if (limit && sent >= limit) {
            active = false;
            PRINT("Done. OFF\r\n");
            return;
        }
    }
    if (!frame_started && (int32_t)(time_ms() - next_frame) >= 0) {
        frame_started = true;
        start_frame();
    }
}

static bool typing;
static void handle_input(char c) {
    static char line[MAX_BYTES + 1];
    static uint8_t length;
    if (typing) {
        if (c == '\r' || c == '\n') {
            typing = false;
            if (length == 0 || length > MAX_BYTES) {
                uart_print("Use 1..128 bytes. Previous text kept.\r\n");
                return;
            }
            line[length] = 0;
            memcpy(saved, line, length + 1);
            start_series(1, PAUSE_MS);
        } else if (length < MAX_BYTES)
            line[length++] = c;
        else
            length = MAX_BYTES + 1;
        return;
    }
    if (c == '>') {
        stop_series();
        length = 0;
        typing = true;
    } else if (c == 'X' || c == 'x') {
        stop_series();
        uart_print("OFF\r\n");
    } else if (!active) {
        switch (c) {
        case 'S':
        case 's':
            start_series(0, PAUSE_MS);
            break;
        case 'T':
        case 't':
            start_series(10, PAUSE_MS);
            break;
        case 'F':
        case 'f':
            start_series(10, FAST_PAUSE_MS);
            break;
        case 'H':
        case 'h':
            start_series(100, PAUSE_MS);
            break;
        }
    }
}

int main(void) {
    PORTB &= ~(1 << LASER);
    DDRB |= (1 << LASER);
    PORTD |= (1 << BUTTON);
    init_board();
    uart_print("TX D8 | 3000 bit/s | >text + Enter | S repeat X stop T 10 F 10 fast H 100\r\n");
    while (1) {
        if (UCSR0A & (1 << RXC0))
            handle_input(UDR0);
        if (!typing && button_clicked())
            handle_input(active ? 'X' : 'S');
        service_series();
    }
}
