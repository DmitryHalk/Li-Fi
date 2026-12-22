#pragma once
#include <stdint.h>

// Синдром указывает позицию одиночной ошибки. Общий бит чётности
// позволяет отличить одиночную ошибку от двойной.
static int decode_word(uint16_t w, int *corrected) {
    uint8_t syndrome = 0, parity = 0;
    for (uint8_t p = 1; p <= 13; ++p) {
        if ((w >> (p - 1)) & 1) {
            parity ^= 1;
            if (p <= 12)
                syndrome ^= p;
        }
    }
    if (syndrome > 12 || (syndrome && !parity))
        return -1;
    if (parity) {
        if (syndrome)
            w ^= 1U << (syndrome - 1);
        ++(*corrected);
    }
    uint8_t b = 0, k = 0;
    for (uint8_t p = 1; p <= 12; ++p)
        if (p & (p - 1))
            b |= ((w >> (p - 1)) & 1) << k++;
    return b;
}
