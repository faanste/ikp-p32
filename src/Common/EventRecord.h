#pragma once
#include <stdint.h>

// Jedan dogadjaj (promena vrednosti tacke) na RTU-u
struct EventRecord {
    uint32_t seq;      // redni broj dogadjaja na RTU-u
    uint16_t pointId;  // indeks tacke
    uint8_t  type;     // 0 = analogna, 1 = digitalna
    uint8_t  quality;  // 0 = GOOD, 1 = INVALID, 2 = COMM_LOST
    float    value;    // za digitalnu: 0 ili 1
    uint64_t timeMs;   // Unix vreme u ms
};