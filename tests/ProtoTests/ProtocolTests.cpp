#include "TestFramework.h"
#include "Protocol/ByteIO.h"
#include "Protocol/Messages.h"

// pravi dogadjaj sa zadatim seq, ostala polja izvodi iz seq
static EventRecord MakeEvent(uint32_t seq) {
    EventRecord e;
    e.seq = seq;
    e.pointId = (uint16_t)(seq % 40);
    e.type = (uint8_t)(seq % 2);
    e.quality = (uint8_t)(seq % 3);
    e.value = (float)seq * 0.5f;
    e.timeMs = 1700000000000ULL + seq;
    return e;
}

static PointRecord MakePoint(uint16_t id) {
    PointRecord p;
    p.pointId = id;
    p.type = (uint8_t)(id % 2);
    p.quality = 0;
    p.value = (float)id + 0.25f;
    p.timeMs = 1700000000000ULL + id;
    return p;
}

static bool SameEvent(EventRecord a, EventRecord b) {
    return a.seq == b.seq && a.pointId == b.pointId && a.type == b.type &&
        a.quality == b.quality && a.value == b.value && a.timeMs == b.timeMs;
}

static bool SamePoint(PointRecord a, PointRecord b) {
    return a.pointId == b.pointId && a.type == b.type && a.quality == b.quality &&
        a.value == b.value && a.timeMs == b.timeMs;
}

// veliki baferi su static da ne bi zauzeli stek
static EventRecord g_events[500];
static EventRecord g_eventsOut[500];
static PointRecord g_points[500];
static PointRecord g_pointsOut[500];
static uint8_t g_buf[MAX_PAYLOAD];

TEST(Byte_LittleEndian) {
    uint8_t b[8];
    ByteWriter w(b, 8);
    w.PutU32(0x01020304);
    w.PutU16(0x0A0B);
    ASSERT_TRUE(w.Ok());
    ASSERT_EQ(w.Size(), 6);
    ASSERT_EQ(b[0], 0x04);
    ASSERT_EQ(b[1], 0x03);
    ASSERT_EQ(b[2], 0x02);
    ASSERT_EQ(b[3], 0x01);
    ASSERT_EQ(b[4], 0x0B);
    ASSERT_EQ(b[5], 0x0A);
}

TEST(Byte_RoundTrip) {
    uint8_t b[32];
    ByteWriter w(b, 32);
    w.PutU8(0xAB);
    w.PutU16(0xBEEF);
    w.PutU32(0xDEADBEEF);
    w.PutU64(0x1122334455667788ULL);
    w.PutF32(-12.75f);
    ASSERT_TRUE(w.Ok());
    ASSERT_EQ(w.Size(), 19);

    ByteReader r(b, w.Size());
    ASSERT_EQ(r.GetU8(), 0xAB);
    ASSERT_EQ(r.GetU16(), 0xBEEF);
    ASSERT_EQ(r.GetU32(), 0xDEADBEEF);
    ASSERT_TRUE(r.GetU64() == 0x1122334455667788ULL);
    ASSERT_TRUE(r.GetF32() == -12.75f);
    ASSERT_TRUE(r.Ok());
    ASSERT_EQ(r.Remaining(), 0);
}

TEST(Byte_PastEnd) {
    uint8_t b[3];
    ByteWriter w(b, 3);
    w.PutU16(1);
    ASSERT_TRUE(w.Ok());
    w.PutU16(2);              // treba 2, ostao 1
    ASSERT_TRUE(!w.Ok());
    ASSERT_EQ(w.Size(), 2);   // nista nije upisano

    ByteReader r(b, 3);
    r.GetU16();
    ASSERT_TRUE(r.Ok());
    ASSERT_EQ(r.GetU32(), 0); // nema 4 bajta
    ASSERT_TRUE(!r.Ok());
}

TEST(Proto_Sizes) {
    ASSERT_EQ(HEADER_SIZE, 12);
    ASSERT_EQ(EVENT_SIZE, 20);
    ASSERT_EQ(POINT_SIZE, 16);
    EventRecord e = MakeEvent(1);
    PointRecord p = MakePoint(1);
    ASSERT_EQ(EncodeEventResp(0, &e, 1, g_buf, MAX_PAYLOAD), 6 + 20);
    ASSERT_EQ(EncodeIntegrityResp(0, &p, 1, g_buf, MAX_PAYLOAD), 6 + 16);
    ASSERT_EQ(EncodeAck(5, g_buf, MAX_PAYLOAD), 4);
}

TEST(Proto_HeaderKnownBytes) {
    MsgHeader h;
    h.type = MSG_EVENT_RESP;
    h.flags = FLAG_OVF | FLAG_MORE;
    h.rtuId = 0x0102;
    h.msgSeq = 0x01020304;
    h.length = 26;
    uint8_t b[12];
    EncodeHeader(h, b);
    ASSERT_EQ(b[0], 0x81);
    ASSERT_EQ(b[1], 0x03);
    ASSERT_EQ(b[2], 0x02);  // rtu_id, nizi bajt prvi
    ASSERT_EQ(b[3], 0x01);
    ASSERT_EQ(b[4], 0x04);  // msg_seq = 04 03 02 01
    ASSERT_EQ(b[5], 0x03);
    ASSERT_EQ(b[6], 0x02);
    ASSERT_EQ(b[7], 0x01);
    ASSERT_EQ(b[8], 26);    // length
    ASSERT_EQ(b[9], 0);
    ASSERT_EQ(b[10], 0);
    ASSERT_EQ(b[11], 0);
}

TEST(Proto_HeaderRoundTrip) {
    uint8_t types[5] = { MSG_EVENT_REQ, MSG_INTEGRITY_REQ, MSG_ACK, MSG_EVENT_RESP, MSG_INTEGRITY_RESP };
    for (int i = 0; i < 5; i++) {
        MsgHeader h;
        h.type = types[i];
        h.flags = FLAG_MORE;
        h.rtuId = 77;
        h.msgSeq = 1000 + i;
        h.length = 4;
        uint8_t b[12];
        EncodeHeader(h, b);
        MsgHeader d;
        ASSERT_TRUE(DecodeHeader(b, &d));
        ASSERT_EQ(d.type, h.type);
        ASSERT_EQ(d.flags, h.flags);
        ASSERT_EQ(d.rtuId, h.rtuId);
        ASSERT_EQ(d.msgSeq, h.msgSeq);
        ASSERT_EQ(d.length, h.length);
    }
}

TEST(Proto_AckRoundTrip) {
    uint32_t n = EncodeAck(123456, g_buf, MAX_PAYLOAD);
    ASSERT_EQ(n, 4);
    uint32_t lastSeq = 0;
    ASSERT_TRUE(DecodeAck(g_buf, n, &lastSeq));
    ASSERT_EQ(lastSeq, 123456);
    ASSERT_TRUE(!DecodeAck(g_buf, 3, &lastSeq));  // prekratak
}

TEST(Proto_EventRespRoundTrip) {
    uint16_t counts[3] = { 0, 1, 500 };
    for (int c = 0; c < 3; c++) {
        uint16_t count = counts[c];
        for (uint16_t i = 0; i < count; i++) g_events[i] = MakeEvent(100 + i);

        uint32_t n = EncodeEventResp(42, g_events, count, g_buf, MAX_PAYLOAD);
        ASSERT_EQ(n, (uint32_t)(6 + count * 20));

        uint32_t lost = 0;
        uint16_t got = 9999;
        ASSERT_TRUE(DecodeEventResp(g_buf, n, &lost, g_eventsOut, 500, &got));
        ASSERT_EQ(lost, 42);
        ASSERT_EQ(got, count);
        for (uint16_t i = 0; i < count; i++) {
            ASSERT_TRUE(SameEvent(g_events[i], g_eventsOut[i]));
        }
    }
}

TEST(Proto_IntegrityRespRoundTrip) {
    uint16_t counts[3] = { 0, 1, 500 };
    for (int c = 0; c < 3; c++) {
        uint16_t count = counts[c];
        for (uint16_t i = 0; i < count; i++) g_points[i] = MakePoint(i);

        uint32_t n = EncodeIntegrityResp(777, g_points, count, g_buf, MAX_PAYLOAD);
        ASSERT_EQ(n, (uint32_t)(6 + count * 16));

        uint32_t snapSeq = 0;
        uint16_t got = 9999;
        ASSERT_TRUE(DecodeIntegrityResp(g_buf, n, &snapSeq, g_pointsOut, 500, &got));
        ASSERT_EQ(snapSeq, 777);
        ASSERT_EQ(got, count);
        for (uint16_t i = 0; i < count; i++) {
            ASSERT_TRUE(SamePoint(g_points[i], g_pointsOut[i]));
        }
    }
}

TEST(Proto_RejectTooLong) {
    MsgHeader h;
    h.type = MSG_EVENT_RESP;
    h.flags = 0;
    h.rtuId = 1;
    h.msgSeq = 1;
    h.length = MAX_PAYLOAD + 1;
    uint8_t b[12];
    EncodeHeader(h, b);
    MsgHeader d;
    ASSERT_TRUE(!DecodeHeader(b, &d));
    h.length = MAX_PAYLOAD;  // tacno MAX_PAYLOAD je jos u redu
    EncodeHeader(h, b);
    ASSERT_TRUE(DecodeHeader(b, &d));
}

TEST(Proto_RejectUnknownType) {
    MsgHeader h;
    h.type = 0x55;
    h.flags = 0;
    h.rtuId = 1;
    h.msgSeq = 1;
    h.length = 0;
    uint8_t b[12];
    EncodeHeader(h, b);
    MsgHeader d;
    ASSERT_TRUE(!DecodeHeader(b, &d));
}

TEST(Proto_RejectShortPayload) {
    for (uint16_t i = 0; i < 3; i++) g_events[i] = MakeEvent(i + 1);
    uint32_t n = EncodeEventResp(0, g_events, 3, g_buf, MAX_PAYLOAD);
    uint32_t lost;
    uint16_t got;
    ASSERT_TRUE(!DecodeEventResp(g_buf, n - 1, &lost, g_eventsOut, 500, &got));  // fali 1 bajt
    ASSERT_TRUE(!DecodeEventResp(g_buf, 5, &lost, g_eventsOut, 500, &got));      // nema ni count
    ASSERT_TRUE(!DecodeEventResp(g_buf, 0, &lost, g_eventsOut, 500, &got));
}

TEST(Proto_RejectCountMismatch) {
    for (uint16_t i = 0; i < 3; i++) g_events[i] = MakeEvent(i + 1);
    uint32_t n = EncodeEventResp(0, g_events, 3, g_buf, MAX_PAYLOAD);
    uint32_t lost;
    uint16_t got;
    g_buf[4] = 4;  // count kaze 4, a u payload-u su 3 dogadjaja
    ASSERT_TRUE(!DecodeEventResp(g_buf, n, &lost, g_eventsOut, 500, &got));
    g_buf[4] = 2;  // count kaze 2, a payload je duzi
    ASSERT_TRUE(!DecodeEventResp(g_buf, n, &lost, g_eventsOut, 500, &got));
    g_buf[4] = 3;  // ispravno, ali u izlaz staju samo 2
    ASSERT_TRUE(!DecodeEventResp(g_buf, n, &lost, g_eventsOut, 2, &got));
    ASSERT_TRUE(DecodeEventResp(g_buf, n, &lost, g_eventsOut, 3, &got));
}

TEST(Proto_EncodeNoRoom) {
    for (uint16_t i = 0; i < 3; i++) g_events[i] = MakeEvent(i + 1);
    uint8_t small[50];  // treba 6 + 3 * 20 = 66
    ASSERT_EQ(EncodeEventResp(0, g_events, 3, small, 50), 0);
}

void RunProtocolTests() {
    RUN_TEST(Byte_LittleEndian);
    RUN_TEST(Byte_RoundTrip);
    RUN_TEST(Byte_PastEnd);
    RUN_TEST(Proto_Sizes);
    RUN_TEST(Proto_HeaderKnownBytes);
    RUN_TEST(Proto_HeaderRoundTrip);
    RUN_TEST(Proto_AckRoundTrip);
    RUN_TEST(Proto_EventRespRoundTrip);
    RUN_TEST(Proto_IntegrityRespRoundTrip);
    RUN_TEST(Proto_RejectTooLong);
    RUN_TEST(Proto_RejectUnknownType);
    RUN_TEST(Proto_RejectShortPayload);
    RUN_TEST(Proto_RejectCountMismatch);
    RUN_TEST(Proto_EncodeNoRoom);
}