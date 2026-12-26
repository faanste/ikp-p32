#include "TestFramework.h"
#include "Protocol/Messages.h"

// veliki baferi su static da ne bi zauzeli stek
static PointRecord g_opPoints[500];
static PointRecord g_opPointsOut[500];
static ChangeRecord g_changes[MAX_CHANGES];
static ChangeRecord g_changesOut[MAX_CHANGES];
static uint8_t g_opBuf[MAX_PAYLOAD];

static PointRecord MakeOpPoint(uint32_t i) {
    PointRecord p;
    p.pointId = (uint16_t)(i % 40);
    p.type = (uint8_t)(i % 2);
    p.quality = (uint8_t)(i % 3);
    p.value = (float)i * 0.25f;
    p.timeMs = 1700000000000ULL + i;
    return p;
}

static bool SameOpPoint(const PointRecord& a, const PointRecord& b) {
    return a.pointId == b.pointId && a.type == b.type && a.quality == b.quality &&
        a.value == b.value && a.timeMs == b.timeMs;
}

TEST(Op_HeaderTypes) {
    uint8_t types[4] = { MSG_OP_HELLO, MSG_OP_SNAPSHOT, MSG_OP_CHANGES, MSG_OP_RTU_STATUS };
    for (int i = 0; i < 4; i++) {
        MsgHeader h;
        h.type = types[i];
        h.flags = 0;
        h.rtuId = 5;
        h.msgSeq = 0;
        h.length = 0;
        uint8_t b[HEADER_SIZE];
        EncodeHeader(h, b);
        MsgHeader d;
        ASSERT_TRUE(DecodeHeader(b, &d));
        ASSERT_EQ(d.type, types[i]);
        ASSERT_EQ(d.rtuId, 5);
    }
}

TEST(Op_SnapshotRoundTrip) {
    uint16_t counts[3] = { 0, 1, 500 };
    for (int c = 0; c < 3; c++) {
        uint16_t count = counts[c];
        for (uint16_t i = 0; i < count; i++) g_opPoints[i] = MakeOpPoint(i);
        uint32_t n = EncodeOpSnapshot(true, g_opPoints, count, g_opBuf, MAX_PAYLOAD);
        ASSERT_EQ(n, (uint32_t)(3 + count * 16));

        bool online = false;
        uint16_t got = 9999;
        ASSERT_TRUE(DecodeOpSnapshot(g_opBuf, n, &online, g_opPointsOut, 500, &got));
        ASSERT_TRUE(online);
        ASSERT_EQ(got, count);
        for (uint16_t i = 0; i < count; i++) ASSERT_TRUE(SameOpPoint(g_opPoints[i], g_opPointsOut[i]));
    }
}

TEST(Op_ChangesRoundTrip) {
    uint16_t counts[3] = { 0, 1, MAX_CHANGES };
    for (int c = 0; c < 3; c++) {
        uint16_t count = counts[c];
        for (uint16_t i = 0; i < count; i++) {
            g_changes[i].rtuId = (uint16_t)(1 + i / 40);
            g_changes[i].point = MakeOpPoint(i);
        }
        uint32_t n = EncodeOpChanges(g_changes, count, g_opBuf, MAX_PAYLOAD);
        ASSERT_EQ(n, (uint32_t)(2 + count * 18));   // 3600 promena = 64.802 B, staje u MAX_PAYLOAD

        uint16_t got = 9999;
        ASSERT_TRUE(DecodeOpChanges(g_opBuf, n, g_changesOut, MAX_CHANGES, &got));
        ASSERT_EQ(got, count);
        for (uint16_t i = 0; i < count; i++) {
            ASSERT_EQ(g_changesOut[i].rtuId, g_changes[i].rtuId);
            ASSERT_TRUE(SameOpPoint(g_changes[i].point, g_changesOut[i].point));
        }
    }
}

TEST(Op_StatusRoundTrip) {
    bool online = false;
    ASSERT_EQ(EncodeOpRtuStatus(true, g_opBuf, MAX_PAYLOAD), 1);
    ASSERT_TRUE(DecodeOpRtuStatus(g_opBuf, 1, &online));
    ASSERT_TRUE(online);
    ASSERT_EQ(EncodeOpRtuStatus(false, g_opBuf, MAX_PAYLOAD), 1);
    ASSERT_TRUE(DecodeOpRtuStatus(g_opBuf, 1, &online));
    ASSERT_TRUE(!online);
    ASSERT_TRUE(!DecodeOpRtuStatus(g_opBuf, 2, &online));   // predugacak
}

TEST(Op_RejectBadLength) {
    for (uint16_t i = 0; i < 3; i++) {
        g_opPoints[i] = MakeOpPoint(i);
        g_changes[i].rtuId = 1;
        g_changes[i].point = g_opPoints[i];
    }
    bool online;
    uint16_t got;
    uint32_t n = EncodeOpSnapshot(true, g_opPoints, 3, g_opBuf, MAX_PAYLOAD);
    ASSERT_TRUE(!DecodeOpSnapshot(g_opBuf, n - 1, &online, g_opPointsOut, 500, &got));  // fali 1 bajt
    ASSERT_TRUE(!DecodeOpSnapshot(g_opBuf, n, &online, g_opPointsOut, 2, &got));        // staju samo 2
    n = EncodeOpChanges(g_changes, 3, g_opBuf, MAX_PAYLOAD);
    ASSERT_TRUE(!DecodeOpChanges(g_opBuf, n - 1, g_changesOut, MAX_CHANGES, &got));
    ASSERT_TRUE(!DecodeOpChanges(g_opBuf, 1, g_changesOut, MAX_CHANGES, &got));         // nema ni count
}

void RunOperatorTests() {
    RUN_TEST(Op_HeaderTypes);
    RUN_TEST(Op_SnapshotRoundTrip);
    RUN_TEST(Op_ChangesRoundTrip);
    RUN_TEST(Op_StatusRoundTrip);
    RUN_TEST(Op_RejectBadLength);
}
