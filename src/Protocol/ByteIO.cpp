#include "Protocol/ByteIO.h"
#include <string.h>

ByteWriter::ByteWriter(uint8_t* b, uint32_t c) {
    buf = b;
    cap = c;
    pos = 0;
    ok = true;
}

void ByteWriter::PutU8(uint8_t v) {
    if (!ok || pos + 1 > cap) {
        ok = false;
        return;
    }
    buf[pos] = v;
    pos++;
}

void ByteWriter::PutU16(uint16_t v) {
    if (!ok || pos + 2 > cap) {
        ok = false;
        return;
    }
    buf[pos] = (uint8_t)(v >> 8);       // najvisi bajt ide prvi
    buf[pos + 1] = (uint8_t)(v & 0xFF);
    pos += 2;
}

void ByteWriter::PutU32(uint32_t v) {
    if (!ok || pos + 4 > cap) {
        ok = false;
        return;
    }
    for (int i = 0; i < 4; i++) {
        buf[pos + i] = (uint8_t)((v >> (8 * (3 - i))) & 0xFF);  // najvisi bajt prvi
    }
    pos += 4;
}

void ByteWriter::PutU64(uint64_t v) {
    if (!ok || pos + 8 > cap) {
        ok = false;
        return;
    }
    for (int i = 0; i < 8; i++) {
        buf[pos + i] = (uint8_t)((v >> (8 * (7 - i))) & 0xFF);
    }
    pos += 8;
}

void ByteWriter::PutF32(float v) {
    // float ima 4 bajta: uzmemo ih kao uint32 i upisemo kao broj
    uint32_t bits;
    memcpy(&bits, &v, 4);
    PutU32(bits);
}

uint32_t ByteWriter::Size() { return pos; }
bool ByteWriter::Ok() { return ok; }


ByteReader::ByteReader(const uint8_t* b, uint32_t l) {
    buf = b;
    len = l;
    pos = 0;
    ok = true;
}

uint8_t ByteReader::GetU8() {
    if (!ok || pos + 1 > len) {
        ok = false;
        return 0;
    }
    uint8_t v = buf[pos];
    pos++;
    return v;
}

uint16_t ByteReader::GetU16() {
    if (!ok || pos + 2 > len) {
        ok = false;
        return 0;
    }
    uint16_t v = (uint16_t)((buf[pos] << 8) | buf[pos + 1]);
    pos += 2;
    return v;
}

uint32_t ByteReader::GetU32() {
    if (!ok || pos + 4 > len) {
        ok = false;
        return 0;
    }
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        v = (v << 8) | buf[pos + i];  // krecemo od najviseg bajta
    }
    pos += 4;
    return v;
}

uint64_t ByteReader::GetU64() {
    if (!ok || pos + 8 > len) {
        ok = false;
        return 0;
    }
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) {
        v = (v << 8) | buf[pos + i];
    }
    pos += 8;
    return v;
}

float ByteReader::GetF32() {
    uint32_t bits = GetU32();
    float v;
    memcpy(&v, &bits, 4);
    return v;
}

uint32_t ByteReader::Remaining() { return len - pos; }
bool ByteReader::Ok() { return ok; }