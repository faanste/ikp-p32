#pragma once
#include <stdint.h>
#include "Common/EventRecord.h"

// Tipovi poruka (polje type u zaglavlju)
const uint8_t MSG_EVENT_REQ = 0x01;  // M -> R, prazan payload
const uint8_t MSG_INTEGRITY_REQ = 0x02;  // M -> R, prazan payload
const uint8_t MSG_ACK = 0x03;  // M -> R, last_seq u32
const uint8_t MSG_EVENT_RESP = 0x81;  // R -> M, lost + count + dogadjaji
const uint8_t MSG_INTEGRITY_RESP = 0x82;  // R -> M, snap_seq + count + tacke

// Poruke za operatere (Faza 7)
const uint8_t MSG_OP_HELLO = 0x10;  // O -> M, prazan payload, prva poruka posle povezivanja
const uint8_t MSG_OP_SNAPSHOT = 0x90;  // M -> O, online + count + tacke jednog RTU-a
const uint8_t MSG_OP_CHANGES = 0x91;  // M -> O, count + promene (bilo koji RTU)
const uint8_t MSG_OP_RTU_STATUS = 0x92;  // M -> O, online u8

// Bitovi u polju flags
const uint8_t FLAG_OVF = 0x01;  // bafer na RTU-u se prepunio
const uint8_t FLAG_MORE = 0x02;  // na RTU-u ima jos dogadjaja

// Velicine na zici (u bajtovima)
const uint32_t HEADER_SIZE = 12;
const uint32_t EVENT_SIZE = 20;
const uint32_t POINT_SIZE = 16;
const uint32_t RESP_START_SIZE = 6;     // lost/snap_seq u32 + count u16
const uint32_t MAX_PAYLOAD = 65536;
const uint32_t CHANGE_SIZE = 18;        // rtu_id u16 + tacka 16 B
const uint32_t SNAP_START_SIZE = 3;     // online u8 + count u16
const uint16_t MAX_CHANGES = 3600;      // najvise promena u jednoj OP_CHANGES poruci

// Zaglavlje poruke (12 B na zici)
struct MsgHeader {
    uint8_t  type;    // MSG_...
    uint8_t  flags;   // FLAG_OVF, FLAG_MORE
    uint16_t rtuId;   // ID RTU-a
    uint32_t msgSeq;  // redni broj zahteva, odgovor vraca isti
    uint32_t length;  // duzina payload-a
};

// Jedna tacka u snimku (16 B na zici)
struct PointRecord {
    uint16_t pointId;
    uint8_t  type;     // 0 = analogna, 1 = digitalna
    uint8_t  quality;  // 0 = GOOD, 1 = INVALID, 2 = COMM_LOST
    float    value;
    uint64_t timeMs;
};

// Jedna promena za operatera (18 B na zici)
struct ChangeRecord {
    uint16_t    rtuId;
    PointRecord point;
};

// Da li je type jedan od poznatih tipova
bool IsKnownType(uint8_t type);

// Pravi zaglavlje. Duzinu (length) kasnije upisuje SendMsg.
MsgHeader MakeHeader(uint8_t type, uint8_t flags, uint16_t rtuId, uint32_t msgSeq);

// Zaglavlje u 12 bajtova. out mora da ima bar HEADER_SIZE mesta.
void EncodeHeader(MsgHeader h, uint8_t* out);

// Cita 12 bajtova. Vraca false za nepoznat type ili length > MAX_PAYLOAD.
bool DecodeHeader(const uint8_t* in, MsgHeader* h);

// Encode funkcije pune payload i vracaju njegovu duzinu (0 ako nema mesta u out).
uint32_t EncodeAck(uint32_t lastSeq, uint8_t* out, uint32_t cap);
uint32_t EncodeEventResp(uint32_t lost, EventRecord* events, uint16_t count,
    uint8_t* out, uint32_t cap);
uint32_t EncodeIntegrityResp(uint32_t snapSeq, PointRecord* points, uint16_t count,
    uint8_t* out, uint32_t cap);

// Decode funkcije citaju payload duzine len. Vracaju false ako payload nije ispravan
// (prekratak, predugacak, count se ne slaze sa len, ili count > maxCount).
bool DecodeAck(const uint8_t* in, uint32_t len, uint32_t* lastSeq);
bool DecodeEventResp(const uint8_t* in, uint32_t len, uint32_t* lost,
    EventRecord* events, uint16_t maxCount, uint16_t* count);
bool DecodeIntegrityResp(const uint8_t* in, uint32_t len, uint32_t* snapSeq,
    PointRecord* points, uint16_t maxCount, uint16_t* count);

// Poruke za operatere (Faza 7), ista pravila kao gore.
uint32_t EncodeOpSnapshot(bool online, const PointRecord* points, uint16_t count,
    uint8_t* out, uint32_t cap);
uint32_t EncodeOpChanges(const ChangeRecord* changes, uint16_t count,
    uint8_t* out, uint32_t cap);
uint32_t EncodeOpRtuStatus(bool online, uint8_t* out, uint32_t cap);
bool DecodeOpSnapshot(const uint8_t* in, uint32_t len, bool* online,
    PointRecord* points, uint16_t maxCount, uint16_t* count);
bool DecodeOpChanges(const uint8_t* in, uint32_t len,
    ChangeRecord* changes, uint16_t maxCount, uint16_t* count);
bool DecodeOpRtuStatus(const uint8_t* in, uint32_t len, bool* online);
