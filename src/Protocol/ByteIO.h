#pragma once
#include <stdint.h>

// Upisuje brojeve u niz bajtova, little-endian (prvo najnizi bajt).
// Ako nema mesta, nista ne upisuje i Ok() postaje false.
class ByteWriter {
public:
    ByteWriter(uint8_t* buf, uint32_t cap);

    void PutU8(uint8_t v);
    void PutU16(uint16_t v);
    void PutU32(uint32_t v);
    void PutU64(uint64_t v);
    void PutF32(float v);

    uint32_t Size();  // koliko je bajtova upisano
    bool Ok();        // false ako smo pokusali da pisemo preko kraja

private:
    uint8_t* buf;
    uint32_t cap;
    uint32_t pos;
    bool ok;
};

// Cita brojeve iz niza bajtova, little-endian.
// Ako nema dovoljno bajtova, vraca 0 i Ok() postaje false.
class ByteReader {
public:
    ByteReader(const uint8_t* buf, uint32_t len);

    uint8_t GetU8();
    uint16_t GetU16();
    uint32_t GetU32();
    uint64_t GetU64();
    float GetF32();

    uint32_t Remaining();  // koliko je bajtova ostalo za citanje
    bool Ok();             // false ako smo pokusali da citamo preko kraja

private:
    const uint8_t* buf;
    uint32_t len;
    uint32_t pos;
    bool ok;
};