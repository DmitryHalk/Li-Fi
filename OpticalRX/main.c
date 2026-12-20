#include "board.h"
#include "hamming.h"
#include "lcd.h"
#include <string.h>

#define MAX_SIGNAL_CHANGE 480  // Максимальное изменение сигнала
#define SIGNAL_BOOST 15        // Коэффициент усиления изменения

static char payload[MAX_BYTES + 1];
static int corrected;
static const char *failure;
static uint8_t byte_index; // 0 — длина, далее данные кадра и CRC

// Таймер запускает АЦП. Обработчик АЦП кладёт результат в кольцевой буфер.
static volatile uint16_t samples[64];
static volatile uint8_t head, tail, overflow;
// За три периода Timer1 набирает ровно 1000 тактов (333, 333, 334).
static volatile uint8_t phase_timer;
ISR(TIMER1_COMPA_vect) {
    if (++phase_timer == 3)
        phase_timer = 0;
    OCR1A = SAMPLE_TICKS - 1 + (phase_timer == 2);
    ADCSRA |= (1 << ADSC);
}
ISR(ADC_vect) {
    uint16_t v = ADC;
    uint8_t next = (head + 1) & 63;
    if (next == tail)
        overflow = 1;
    else {
        samples[head] = v;
        head = next;
    }
}

// В историю попадают уже обработанные отсчёты. Хватает 128 значений:
// маркер из 16 бит и 28 бит преамбулы при двух отсчётах на бит.
static int history[128], previous[2];
static uint8_t pos;
static uint32_t ok, bad;

static void reset_rx(void) {
    ok = bad = 0;
    TCCR1B = 0;
    TIMSK1 = 0;
    ADCSRA = 0;
    for (uint8_t i = 0; i < 128; i++)
        history[i] = 0;
    previous[0] = previous[1] = 0;
    pos = 0;
    head = tail = overflow = 0;

    // Опорное напряжение AVcc, канал ADC0. Делитель АЦП 64.
    ADMUX = (1 << REFS0);
    const uint8_t divider = (1 << ADPS2) | (1 << ADPS1);
    ADCSRA = (1 << ADEN) | (1 << ADIF) | (1 << ADIE) | divider;
    TCCR1A = 0;
    TCNT1 = 0;
    phase_timer = 0;
    OCR1A = SAMPLE_TICKS - 1;
    TIFR1 = (1 << OCF1A);
    TIMSK1 = (1 << OCIE1A);
    TCCR1B = (1 << WGM12) | (1 << CS11);
}

// Разность отсчётов за один бит компенсирует инерцию датчика.
static int next_sample(void) {
    while (head == tail) {
    }
    int v = samples[tail];
    tail = (tail + 1) & 63;
    uint8_t phase = pos & 1;
    int delta = v - previous[phase];
    previous[phase] = v;
    if (delta > MAX_SIGNAL_CHANGE)
        delta = MAX_SIGNAL_CHANGE;
    if (delta < -MAX_SIGNAL_CHANGE)
        delta = -MAX_SIGNAL_CHANGE;
    int value = v + SIGNAL_BOOST * delta;
    history[pos] = value;
    pos = (pos + 1) & 127;
    return value;
}

// age отсчитывается в битах от последнего отсчёта той же фазы.
static inline int recent(uint8_t age) {
    return history[(pos - 1 - 2 * age) & 127];
}

typedef struct {
    int threshold;
    int direction;
    int contrast;
} Signal;

// Маркер содержит поровну нулей и единиц. По нему находим
// порог и полярность заново перед каждым байтом.
static Signal measure_marker(bool first) {
    Signal none = {0, 0, 0};
    uint16_t marker = first ? FRAME_MARKER : BYTE_MARKER;
    if (first) {
        // Стартовая метка заканчивается на 0110 либо на инверсию 1001.
        int a = recent(0), b = recent(1), c = recent(2), d = recent(3);
        bool direct = a < b && a < c && d < b && d < c;
        bool inverse = a > b && a > c && d > b && d > c;
        if (!direct && !inverse)
            return none;
    }
    int32_t sum = 0;
    for (uint8_t i = 0; i < MARKER_BITS; i++)
        sum += recent(i);
    int mid = sum / MARKER_BITS;
    int sign = 0;
    int32_t contrast = 0;
    for (uint8_t i = 0; i < MARKER_BITS; i++) {
        int diff = recent(i) - mid;
        int polarity = ((diff > 0) == (marker & 1)) ? 1 : -1;
        if (i == 0)
            sign = polarity;
        else if (polarity != sign)
            return none;
        marker >>= 1;
        contrast += abs(diff);
    }
    int strength = contrast / MARKER_BITS;
    if (strength < 12 || (first && strength < 20))
        return none;
    if (first) {
        // Проверяем 14 пар преамбулы, чтобы не принять случайный шум за начало.
        uint8_t matches = 0;
        for (uint8_t i = 16; i < 44; i += 2) {
            if ((recent(i + 1) - recent(i)) * sign >= strength / 2)
                matches++;
        }
        if (matches < 12)
            return none;
    }
    Signal signal = {mid, sign, strength};
    return signal;
}

// В начале кадра ищем метку постоянно. Внутри кадра проверяем
// 6 отсчётов рядом с ожидаемым концом 16-битной метки.
static bool timed_out;
static bool waiting_expired(void);
static int read_byte(bool first) {
    if (!first) {
        for (uint8_t i = 0; i < 2 * MARKER_BITS - 3; i++)
            next_sample();
    }
    Signal best = {0, 0, 0};
    bool one_ahead = false;
    for (uint8_t i = 0; first || i < 6; i++) {
        next_sample();
        if (overflow || (first && (UCSR0A & (1 << RXC0))))
            return -1;
        // Пока ждём кадр, обновляем LCD по одному байту при пустой очереди АЦП.
        if (first && !best.contrast && head == tail)
            lcd_tick(time_ms());
        if (first && !i && waiting_expired()) {
            timed_out = true;
            return -1;
        }
        Signal current = measure_marker(first);
        if (current.contrast > best.contrast)
            best = current;
        else if (best.contrast > 0) {
            one_ahead = true;
            break;
        }
    }
    if (!best.contrast) {
        failure = "marker";
        return -1;
    }

    // От последнего бита метки до первого бита данных два отсчёта.
    uint16_t word = 0;
    for (uint8_t i = 0; i < WORD_BITS; i++) {
        if (i || !one_ahead)
            next_sample();
        int value = next_sample();
        if ((value - best.threshold) * best.direction > 0)
            word |= 1U << i;
    }
    if (overflow)
        return -1;
    int result = decode_word(word, &corrected);
    if (result < 0)
        failure = "hamming";
    return result;
}

static bool receive(int field) {
    int len = field > MAX_BYTES ? field - 128 : field;
    if (field > 129 + CHUNK || field == 129)
        return false;
    if (len < 1 || len > MAX_BYTES)
        return false;
    uint16_t crc = crc16_update(0xffff, field);
    for (int i = 0; i < len; i++) {
        byte_index++;
        int b = read_byte(false);
        if (b < 0)
            return false;
        payload[i] = b;
        crc = crc16_update(crc, b);
    }
    payload[len] = 0;
    byte_index++;
    int high = read_byte(false);
    if (high < 0)
        return false;
    byte_index++;
    int low = read_byte(false);
    if (low < 0)
        return false;
    failure = "crc";
    return (((uint16_t)high << 8) | low) == crc;
}

static void stats(void) {
    PRINT(" OK=");
    number(ok);
    PRINT(" BAD=");
    number(bad);
    PRINT("\r\n");
}

// Буфер общий для двух режимов. ЖК-дисплей читает его до следующего сообщения.
static char text[STREAM_MAX + 1];
static uint16_t total;
static uint8_t expected, session;
static bool assembling;
static uint32_t deadline;

static bool waiting_expired(void) {
    return assembling && (int32_t)(time_ms() - deadline) >= 0;
}

static void incomplete(void) {
    assembling = false;
    text[0] = 0;
    PRINT("\r\nINCOMPLETE\r\n");
    lcd_show("Incomplete");
}

static void accept_block(uint8_t n) {
    uint8_t tag = payload[0];
    uint8_t seq = tag & 31;
    uint8_t id = (tag >> 5) & 3;
    if (!seq) {
        if (assembling)
            incomplete();
        assembling = true;
        session = id;
        expected = 0;
        total = 0;
        lcd_show("Receiving...");
        PRINT("STREAM: ");
    }
    if (!assembling || seq != expected || id != session || total + n > STREAM_MAX) {
        incomplete();
        return;
    }
    memcpy(text + total, payload + 1, n);
    total += n;
    text[total] = 0;
    uart_print(payload + 1);
    expected++;
    deadline = time_ms() + 2500;
    if (tag & 128) {
        assembling = false;
        lcd_show(text);
        PRINT("\r\nComplete bytes=");
        number(total);
        stats();
    }
}

int main(void) {
    init_board();
    PRINT("RX A0 | 3000 bit/s | R=reset ?=stats\r\n");
    if (!lcd_init())
        PRINT("UART only\r\n");
    reset_rx();
    while (1) {
        if (UCSR0A & (1 << RXC0)) {
            int c = UDR0;
            if (c == 'R' || c == 'r') {
                if (assembling)
                    incomplete();
                reset_rx();
                PRINT("Reset\r\n");
            } else if (c == '?')
                stats();
        }

        // После печати и обновления дисплея начинаем с новых отсчётов.
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
            tail = head;
            overflow = 0;
        }
        corrected = 0;
        failure = "length";
        byte_index = 0;
        int len = read_byte(true);
        if (timed_out) {
            timed_out = false;
            incomplete();
            continue;
        }
        if (len < 0 && (UCSR0A & (1 << RXC0)))
            continue;
        if (receive(len)) {
            ok++;
            if (len > MAX_BYTES) {
                accept_block(len - 129);
                continue;
            }
            if (assembling)
                incomplete();
            PRINT("RX: ");
            uart_print(payload);
            PRINT(" corrected=");
            number(corrected);
            if (strcmp(text, payload)) {
                strcpy(text, payload);
                lcd_show(text);
            }
        } else if (overflow) {
            PRINT("OVERRUN");
        } else {
            if (assembling)
                incomplete();
            bad++;
            PRINT("BAD ");
            uart_print(failure);
            PRINT(" byte=");
            number(byte_index);
        }
        stats();
    }
}
