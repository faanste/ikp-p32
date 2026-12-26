#include "Protocol/Messages.h"
#include "Protocol/ByteIO.h"

bool IsKnownType(uint8_t type) {
    return type == MSG_EVENT_REQ || type == MSG_INTEGRITY_REQ || type == MSG_ACK ||
        type == MSG_EVENT_RESP || type == MSG_INTEGRITY_RESP ||
        type == MSG_OP_HELLO || type == MSG_OP_SNAPSHOT ||
        type == MSG_OP_CHANGES || type == MSG_OP_RTU_STATUS;
}

MsgHeader MakeHeader(uint8_t type, uint8_t flags, uint16_t rtuId, uint32_t msgSeq) {
    MsgHeader h;
    h.type = type;
    h.flags = flags;
    h.rtuId = rtuId;
    h.msgSeq = msgSeq;
    h.length = 0;
    return h;
}

void EncodeHeader(MsgHeader h, uint8_t* out) {
    ByteWriter w(out, HEADER_SIZE);
    w.PutU8(h.type);      // offset 0
    w.PutU8(h.flags);     // offset 1
    w.PutU16(h.rtuId);    // offset 2
    w.PutU32(h.msgSeq);   // offset 4
    w.PutU32(h.length);   // offset 8
}

bool DecodeHeader(const uint8_t* in, MsgHeader* h) {
    ByteReader r(in, HEADER_SIZE);
    h->type = r.GetU8();
    h->flags = r.GetU8();
    h->rtuId = r.GetU16();
    h->msgSeq = r.GetU32();
    h->length = r.GetU32();
    if (!IsKnownType(h->type)) return false;
    if (h->length > MAX_PAYLOAD) return false;
    return true;
}

uint32_t EncodeAck(uint32_t lastSeq, uint8_t* out, uint32_t cap) {
    ByteWriter w(out, cap);
    w.PutU32(lastSeq);
    if (!w.Ok()) return 0;
    return w.Size();
}

// jedan dogadjaj = 20 B, polje po polje
static void WriteEvent(ByteWriter& w, EventRecord e) {
    w.PutU32(e.seq);
    w.PutU16(e.pointId);
    w.PutU8(e.type);
    w.PutU8(e.quality);
    w.PutF32(e.value);
    w.PutU64(e.timeMs);
}

static EventRecord ReadEvent(ByteReader& r) {
    EventRecord e;
    e.seq = r.GetU32();
    e.pointId = r.GetU16();
    e.type = r.GetU8();
    e.quality = r.GetU8();
    e.value = r.GetF32();
    e.timeMs = r.GetU64();
    return e;
}

// jedna tacka = 16 B, polje po polje
static void WritePoint(ByteWriter& w, PointRecord p) {
    w.PutU16(p.pointId);
    w.PutU8(p.type);
    w.PutU8(p.quality);
    w.PutF32(p.value);
    w.PutU64(p.timeMs);
}

static PointRecord ReadPoint(ByteReader& r) {
    PointRecord p;
    p.pointId = r.GetU16();
    p.type = r.GetU8();
    p.quality = r.GetU8();
    p.value = r.GetF32();
    p.timeMs = r.GetU64();
    return p;
}

uint32_t EncodeEventResp(uint32_t lost, EventRecord* events, uint16_t count,
    uint8_t* out, uint32_t cap) {
    ByteWriter w(out, cap);
    w.PutU32(lost);
    w.PutU16(count);
    for (uint16_t i = 0; i < count; i++) {
        WriteEvent(w, events[i]);
    }
    if (!w.Ok()) return 0;
    return w.Size();
}

uint32_t EncodeIntegrityResp(uint32_t snapSeq, PointRecord* points, uint16_t count,
    uint8_t* out, uint32_t cap) {
    ByteWriter w(out, cap);
    w.PutU32(snapSeq);
    w.PutU16(count);
    for (uint16_t i = 0; i < count; i++) {
        WritePoint(w, points[i]);
    }
    if (!w.Ok()) return 0;
    return w.Size();
}

bool DecodeAck(const uint8_t* in, uint32_t len, uint32_t* lastSeq) {
    if (len != 4) return false;
    ByteReader r(in, len);
    *lastSeq = r.GetU32();
    return r.Ok();
}

bool DecodeEventResp(const uint8_t* in, uint32_t len, uint32_t* lost,
    EventRecord* events, uint16_t maxCount, uint16_t* count) {
    ByteReader r(in, len);
    *lost = r.GetU32();
    uint16_t n = r.GetU16();
    if (!r.Ok()) return false;                                  // krace od 6 B
    if (len != RESP_START_SIZE + n * EVENT_SIZE) return false;  // count se ne slaze sa length
    if (n > maxCount) return false;                             // nema mesta u events
    for (uint16_t i = 0; i < n; i++) {
        events[i] = ReadEvent(r);
    }
    *count = n;
    return r.Ok();
}

bool DecodeIntegrityResp(const uint8_t* in, uint32_t len, uint32_t* snapSeq,
    PointRecord* points, uint16_t maxCount, uint16_t* count) {
    ByteReader r(in, len);
    *snapSeq = r.GetU32();
    uint16_t n = r.GetU16();
    if (!r.Ok()) return false;
    if (len != RESP_START_SIZE + n * POINT_SIZE) return false;
    if (n > maxCount) return false;
    for (uint16_t i = 0; i < n; i++) {
        points[i] = ReadPoint(r);
    }
    *count = n;
    return r.Ok();
}

// ------------------------------------------------------------------------
// Poruke za operatere (Faza 7)
// ------------------------------------------------------------------------

uint32_t EncodeOpSnapshot(bool online, const PointRecord* points, uint16_t count,
    uint8_t* out, uint32_t cap) {
    ByteWriter w(out, cap);
    w.PutU8(online ? 1 : 0);
    w.PutU16(count);
    for (uint16_t i = 0; i < count; i++) {
        WritePoint(w, points[i]);
    }
    if (!w.Ok()) return 0;
    return w.Size();
}

uint32_t EncodeOpChanges(const ChangeRecord* changes, uint16_t count,
    uint8_t* out, uint32_t cap) {
    ByteWriter w(out, cap);
    w.PutU16(count);
    for (uint16_t i = 0; i < count; i++) {
        w.PutU16(changes[i].rtuId);
        WritePoint(w, changes[i].point);
    }
    if (!w.Ok()) return 0;
    return w.Size();
}

uint32_t EncodeOpRtuStatus(bool online, uint8_t* out, uint32_t cap) {
    ByteWriter w(out, cap);
    w.PutU8(online ? 1 : 0);
    if (!w.Ok()) return 0;
    return w.Size();
}

bool DecodeOpSnapshot(const uint8_t* in, uint32_t len, bool* online,
    PointRecord* points, uint16_t maxCount, uint16_t* count) {
    ByteReader r(in, len);
    *online = r.GetU8() != 0;
    uint16_t n = r.GetU16();
    if (!r.Ok()) return false;                                 // krace od 3 B
    if (len != SNAP_START_SIZE + n * POINT_SIZE) return false; // count se ne slaze sa length
    if (n > maxCount) return false;                            // nema mesta u points
    for (uint16_t i = 0; i < n; i++) {
        points[i] = ReadPoint(r);
    }
    *count = n;
    return r.Ok();
}

bool DecodeOpChanges(const uint8_t* in, uint32_t len,
    ChangeRecord* changes, uint16_t maxCount, uint16_t* count) {
    ByteReader r(in, len);
    uint16_t n = r.GetU16();
    if (!r.Ok()) return false;
    if (len != 2 + n * CHANGE_SIZE) return false;
    if (n > maxCount) return false;
    for (uint16_t i = 0; i < n; i++) {
        changes[i].rtuId = r.GetU16();
        changes[i].point = ReadPoint(r);
    }
    *count = n;
    return r.Ok();
}

bool DecodeOpRtuStatus(const uint8_t* in, uint32_t len, bool* online) {
    if (len != 1) return false;
    ByteReader r(in, len);
    *online = r.GetU8() != 0;
    return r.Ok();
}
