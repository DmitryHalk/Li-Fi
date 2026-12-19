#pragma once
#include <stdint.h>

// Расширенный Хэмминг (13,8). Позиции 1,2,4,8 и 13 контрольные.
static uint16_t encode_byte(uint8_t b) {
    uint16_t w = 0;
    uint8_t check = 0;
    for (uint8_t p = 1; p <= 12; ++p) {
        if ((p & (p - 1)) == 0)
            continue;
        if (b & 1) {
            w |= 1U << (p - 1);
            check ^= p;
        }
        b >>= 1;
    }
    for (uint8_t p = 1; p <= 8; p *= 2)
        if (check & p)
            w |= 1U << (p - 1);
    uint8_t parity = 0;
    for (uint8_t i = 0; i < 12; ++i)
        parity ^= (w >> i) & 1;
    return w | ((uint16_t)parity << 12);
}
