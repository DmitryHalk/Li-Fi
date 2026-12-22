#pragma once
#include <stdint.h>

// CRC-16/CCITT-FALSE
static uint16_t crc16_update(uint16_t c, uint8_t b) {
    c ^= (uint16_t)b << 8;
    for (uint8_t i = 0; i < 8; ++i)
        c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1;
    return c;
}
