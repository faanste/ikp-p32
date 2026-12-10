#include "TestFramework.h"
#include "DataStructures/EventRing.h"
#include <stdlib.h>

// pravi dogadjaj sa zadatim seq
static EventRecord MakeEvent(uint32_t seq) {
    EventRecord e;
    e.seq = seq;
    e.pointId = 0;
    e.type = 0;
    e.quality = 0;
    e.value = 0;
    e.timeMs = 0;
    return e;
}

TEST(Ring_Empty) {
    EventRing r(4);
    EventRing dst(4);
    EventRecord buf[4];
    ASSERT_TRUE(r.IsEmpty());
    ASSERT_EQ(r.Count(), 0);
    ASSERT_EQ(r.Free(), 4);
    ASSERT_EQ(r.CopyTo(buf, 4), 0);
    ASSERT_EQ(r.MoveTo(dst, 4), 0);
    ASSERT_EQ(r.AckUpTo(100), 0);
    ASSERT_EQ(r.Clear(), 0);
}

TEST(Ring_Order) {
    EventRing r(8);
    for (uint32_t s = 1; s <= 5; s++) r.Push(MakeEvent(s));
    EventRecord buf[8];
    ASSERT_EQ(r.CopyTo(buf, 8), 5);
    for (uint32_t i = 0; i < 5; i++) ASSERT_EQ(buf[i].seq, i + 1);
}

TEST(Ring_WrapAround) {
    // kapacitet 4, 20 upisa: posle svaka 2 upisa prebaci u inflight i potvrdi
    EventRing ring(4);
    EventRing inflight(2);
    uint32_t seq = 1;
    for (int i = 0; i < 10; i++) {
        ring.Push(MakeEvent(seq++));
        ring.Push(MakeEvent(seq++));
        ASSERT_EQ(ring.MoveTo(inflight, 2), 2);
        EventRecord buf[2];
        inflight.CopyTo(buf, 2);
        ASSERT_EQ(buf[0].seq, seq - 2);
        ASSERT_EQ(buf[1].seq, seq - 1);
        ASSERT_EQ(inflight.AckUpTo(buf[1].seq), 2);
    }
    ASSERT_TRUE(ring.IsEmpty());
    ASSERT_TRUE(inflight.IsEmpty());
}

TEST(Ring_Overflow) {
    // kapacitet 4, 6 upisa: dva puta se gazi, ostaju seq 3, 4, 5, 6
    EventRing r(4);
    int overwritten = 0;
    for (uint32_t s = 1; s <= 6; s++) {
        if (r.Push(MakeEvent(s))) overwritten++;
    }
    ASSERT_EQ(overwritten, 2);
    EventRecord buf[4];
    ASSERT_EQ(r.CopyTo(buf, 4), 4);
    ASSERT_EQ(buf[0].seq, 3);
    ASSERT_EQ(buf[3].seq, 6);
}

TEST(Ring_MoveToFullDst) {
    EventRing src(4);
    EventRing dst(2);
    for (uint32_t s = 1; s <= 4; s++) src.Push(MakeEvent(s));
    ASSERT_EQ(src.MoveTo(dst, 10), 2);   // dst ima mesta samo za 2
    ASSERT_EQ(src.MoveTo(dst, 10), 0);   // dst je pun
    ASSERT_EQ(src.Count(), 2);
}

TEST(Ring_AckUpTo) {
    EventRing r(8);
    for (uint32_t s = 10; s <= 14; s++) r.Push(MakeEvent(s));
    ASSERT_EQ(r.AckUpTo(9), 0);      // manji od prvog: nista
    ASSERT_EQ(r.AckUpTo(11), 2);     // brise 10 i 11
    ASSERT_EQ(r.AckUpTo(1000), 3);   // veci od poslednjeg: sve
    ASSERT_TRUE(r.IsEmpty());
}

TEST(Ring_CopyTwiceWithoutAck) {
    // bez ACK-a CopyTo dvaput vraca iste dogadjaje
    EventRing r(4);
    for (uint32_t s = 1; s <= 3; s++) r.Push(MakeEvent(s));
    EventRecord a[4];
    EventRecord b[4];
    ASSERT_EQ(r.CopyTo(a, 4), 3);
    ASSERT_EQ(r.CopyTo(b, 4), 3);
    for (int i = 0; i < 3; i++) ASSERT_EQ(a[i].seq, b[i].seq);
}

TEST(Ring_Random100k) {
    // 100.000 nasumicnih operacija; uvek mora da vazi:
    // upisano = potvrdjeno + pregazeno + obrisano + u ringu + u inflight-u
    EventRing ring(32);
    EventRing inflight(8);
    int written = 0, acked = 0, overwritten = 0, cleared = 0;
    uint32_t seq = 1;
    srand(12345);
    for (int i = 0; i < 100000; i++) {
        int r = rand() % 100;
        if (r < 60) {
            if (ring.Push(MakeEvent(seq++))) overwritten++;
            written++;
        }
        else if (r < 80) {
            ring.MoveTo(inflight, 1 + rand() % 8);
        }
        else if (r < 98) {
            EventRecord buf[8];
            uint32_t n = inflight.CopyTo(buf, 8);
            if (n > 0) acked += inflight.AckUpTo(buf[rand() % n].seq);
        }
        else {
            cleared += ring.Clear();
            cleared += inflight.Clear();
        }
        ASSERT_EQ(written, acked + overwritten + cleared + ring.Count() + inflight.Count());
    }
}

void RunEventRingTests() {
    RUN_TEST(Ring_Empty);
    RUN_TEST(Ring_Order);
    RUN_TEST(Ring_WrapAround);
    RUN_TEST(Ring_Overflow);
    RUN_TEST(Ring_MoveToFullDst);
    RUN_TEST(Ring_AckUpTo);
    RUN_TEST(Ring_CopyTwiceWithoutAck);
    RUN_TEST(Ring_Random100k);
}