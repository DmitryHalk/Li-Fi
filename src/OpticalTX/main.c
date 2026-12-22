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

// 1..128 — обычная длина. 130..193 — поток с заголовком в первом байте.
static void prepare(const char *message, uint8_t len, uint8_t tag, bool stream) {
    uint8_t field = stream ? 129 + len : len;
    uint16_t crc = crc16_update(0xffff, field);
    words[0] = encode_byte(field);
    uint8_t pos = 1;
    if (stream) {
        words[pos++] = encode_byte(tag);
        crc = crc16_update(crc, tag);
    }
    for (uint8_t i = 0; i < len; i++) {
        uint8_t b = message[i];
        words[pos++] = encode_byte(b);
        crc = crc16_update(crc, b);
    }
    words[pos++] = encode_byte(crc >> 8);
    words[pos++] = encode_byte(crc & 255);
    word_count = pos;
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
    prepare(saved, strlen(saved), 0, false);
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

// UART быстрее оптического канала. Очередь принимает данные и во время
// кодирования очередного блока. Строка хранится до конца передачи.
static volatile uint8_t queue[64], in, out;
static volatile bool lost;
ISR(USART_RX_vect) {
    uint8_t status = UCSR0A;
    uint8_t c = UDR0;
    uint8_t next = (in + 1) & 63;
    if (next == out || (status & ((1 << DOR0) | (1 << FE0)))) {
        lost = true;
        return;
    }
    queue[in] = c;
    in = next;
}

static char line[STREAM_MAX + 1];
static uint16_t length, used;
static uint8_t sequence, session;
static bool typing, stream, pending, last;
static uint32_t ready_at;

static void cancel(void) {
    stop_series();
    typing = stream = pending = false;
}

static void service_stream(void) {
    if (sending)
        return;
    if (pending) {
        pending = false;
        if (last) {
            stream = false;
            PRINT("Stream sent. OFF\r\n");
            return;
        }
        ready_at = time_ms() + 160;
    }
    if ((int32_t)(time_ms() - ready_at) < 0)
        return;
    uint16_t remaining = length - used;
    if (typing && remaining <= CHUNK)
        return;
    // Не разрываем многобайтный символ между кадрами.
    uint8_t n = remaining > CHUNK ? CHUNK : remaining;
    while (n && n < remaining && (line[used + n] & 0xC0) == 0x80)
        n--;
    if (!n) {
        cancel();
        PRINT("Empty or invalid block\r\n");
        return;
    }
    last = !typing && n == remaining;
    // Бит 7 — конец, биты 6..5 — номер сеанса, 4..0 — номер блока.
    uint8_t tag = (last ? 128 : 0) | (session << 5) | sequence++;
    prepare(line + used, n, tag, true);
    used += n;
    pending = true;
    start_frame();
}

static bool discard;
static void handle_input(char c) {
    bool end = c == '\r' || c == '\n';
    if (discard) {
        if (end)
            discard = false;
        return;
    }
    if (typing) {
        if (end) {
            typing = false;
            if (!stream && length) {
                memcpy(saved, line, length);
                saved[length] = 0;
                start_series(1, PAUSE_MS);
            }
        } else if (length < (stream ? STREAM_MAX : MAX_BYTES) && c) {
            line[length++] = c;
        } else {
            cancel();
            discard = true;
            PRINT("Input rejected: max 128 or 1024 bytes\r\n");
        }
        return;
    }
    if (end)
        return;
    if (c == 'X' || c == 'x') {
        cancel();
        PRINT("OFF\r\n");
    } else if (stream) {
        discard = true;
        PRINT("Busy. Wait for OFF\r\n");
    } else if (c == '>' || c == '!') {
        stop_series();
        typing = true;
        stream = c == '!';
        length = used = sequence = 0;
        session = (session + 1) & 3;
        ready_at = time_ms();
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
    UCSR0B |= (1 << RXCIE0);
    PRINT("TX 3000 | >text 128 | !stream 1024 | S X T F H\r\n");
    while (1) {
        if (lost) {
            cancel();
            ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
                out = in;
                lost = false;
            }
            discard = true;
            PRINT("UART error. Send blank line\r\n");
        }
        if (out != in) {
            char c = queue[out];
            out = (out + 1) & 63;
            handle_input(c);
        }
        if (button_clicked()) {
            if (stream || active) {
                discard = typing;
                cancel();
            } else if (!typing)
                start_series(0, PAUSE_MS);
        }
        if (stream)
            service_stream();
        else
            service_series();
    }
}
