#include "TestFramework.h"
#include "DataStructures/JobDeque.h"
#include "Common/Thread.h"
#include "Common/Time.h"

static Job MakeJob(uint16_t rtuId, uint8_t kind) {
    Job j;
    j.rtuId = rtuId;
    j.kind = kind;
    return j;
}

TEST(Deque_Fifo) {
    JobDeque q(8);
    q.PushBack(MakeJob(1, JOB_EVENT_POLL));
    q.PushBack(MakeJob(2, JOB_EVENT_POLL));
    q.PushBack(MakeJob(3, JOB_EVENT_POLL));
    Job j;
    ASSERT_TRUE(q.Pop(&j, 0)); ASSERT_EQ(j.rtuId, 1);
    ASSERT_TRUE(q.Pop(&j, 0)); ASSERT_EQ(j.rtuId, 2);
    ASSERT_TRUE(q.Pop(&j, 0)); ASSERT_EQ(j.rtuId, 3);
}

TEST(Deque_PushFrontGoesFirst) {
    JobDeque q(8);
    q.PushBack(MakeJob(1, JOB_EVENT_POLL));
    q.PushFront(MakeJob(2, JOB_INTEGRITY));
    Job j;
    ASSERT_TRUE(q.Pop(&j, 0));
    ASSERT_EQ(j.rtuId, 2);
}

TEST(Deque_NoDuplicate) {
    JobDeque q(8);
    ASSERT_TRUE(q.PushBack(MakeJob(7, JOB_EVENT_POLL)));
    ASSERT_TRUE(!q.PushBack(MakeJob(7, JOB_EVENT_POLL)));
    ASSERT_EQ(q.Count(), 1);
}

TEST(Deque_PushFrontReplaces) {
    // integrity za RTU 2 zamenjuje njegov event poll, broj poslova ostaje 3
    JobDeque q(8);
    q.PushBack(MakeJob(1, JOB_EVENT_POLL));
    q.PushBack(MakeJob(2, JOB_EVENT_POLL));
    q.PushBack(MakeJob(3, JOB_EVENT_POLL));
    ASSERT_TRUE(q.PushFront(MakeJob(2, JOB_INTEGRITY)));
    ASSERT_EQ(q.Count(), 3);
    Job j;
    ASSERT_TRUE(q.Pop(&j, 0)); ASSERT_EQ(j.rtuId, 2); ASSERT_EQ(j.kind, JOB_INTEGRITY);
    ASSERT_TRUE(q.Pop(&j, 0)); ASSERT_EQ(j.rtuId, 1);
    ASSERT_TRUE(q.Pop(&j, 0)); ASSERT_EQ(j.rtuId, 3);
    ASSERT_TRUE(!q.Pop(&j, 0));   // vise nema nista (semafor = broj poslova)
}

TEST(Deque_PopTimeout) {
    JobDeque q(4);
    Job j;
    uint64_t start = NowMonoMs();
    ASSERT_TRUE(!q.Pop(&j, 50));
    ASSERT_TRUE(NowMonoMs() - start >= 40);   // Windows tajmer ima gresku ~15 ms
}

TEST(Deque_Full) {
    JobDeque q(2);
    ASSERT_TRUE(q.PushBack(MakeJob(1, JOB_EVENT_POLL)));
    ASSERT_TRUE(q.PushBack(MakeJob(2, JOB_EVENT_POLL)));
    ASSERT_TRUE(!q.PushBack(MakeJob(3, JOB_EVENT_POLL)));
}

// ----- 4 niti ubacuju, 4 niti uzimaju, svaka po 10.000 poslova -----

struct DequeTestData {
    JobDeque* q;
    int producerIndex;      // koji je proizvodjac (0..3)
    volatile LONG* taken;   // koliko je poslova uzeto ukupno
    volatile LONG* sum;     // zbir svih uzetih rtuId
};

static void ProducerThread(void* arg) {
    DequeTestData* d = (DequeTestData*)arg;
    for (int i = 0; i < 10000; i++) {
        Job j = MakeJob((uint16_t)(d->producerIndex * 10000 + i), JOB_EVENT_POLL);
        while (!d->q->PushBack(j)) {
            Sleep(0);   // red je pun, probaj ponovo
        }
    }
}

static void ConsumerThread(void* arg) {
    DequeTestData* d = (DequeTestData*)arg;
    Job j;
    while (InterlockedCompareExchange(d->taken, 0, 0) < 40000) {
        if (d->q->Pop(&j, 20)) {
            InterlockedIncrement(d->taken);
            InterlockedExchangeAdd(d->sum, j.rtuId);
        }
    }
}

TEST(Deque_FourProducersFourConsumers) {
    JobDeque q(64);
    volatile LONG taken = 0;
    volatile LONG sum = 0;
    DequeTestData data[4];
    Thread producers[4];
    Thread consumers[4];

    for (int i = 0; i < 4; i++) {
        data[i].q = &q;
        data[i].producerIndex = i;
        data[i].taken = &taken;
        data[i].sum = &sum;
        consumers[i].Start(ConsumerThread, &data[i]);
        producers[i].Start(ProducerThread, &data[i]);
    }
    for (int i = 0; i < 4; i++) {
        producers[i].Join(30000);
        consumers[i].Join(30000);
    }
    ASSERT_EQ(taken, 40000);
    ASSERT_EQ(sum, 39999LL * 40000 / 2);   // 0 + 1 + ... + 39999
    ASSERT_EQ(q.Count(), 0);
}

// ----- Close budi 4 niti koje cekaju u Pop -----

static void WaitingThread(void* arg) {
    JobDeque* q = (JobDeque*)arg;
    Job j;
    q->Pop(&j, 10000);
}

TEST(Deque_CloseWakesThreads) {
    JobDeque q(4);
    Thread t[4];
    for (int i = 0; i < 4; i++) t[i].Start(WaitingThread, &q);
    Sleep(100);   // sacekaj da sve 4 niti udju u Pop

    uint64_t start = NowMonoMs();
    q.Close();
    bool allDone = true;
    for (int i = 0; i < 4; i++) {
        if (!t[i].Join(2000)) allDone = false;
    }
    ASSERT_TRUE(allDone);
    ASSERT_TRUE(NowMonoMs() - start < 100);
}

void RunJobDequeTests() {
    RUN_TEST(Deque_Fifo);
    RUN_TEST(Deque_PushFrontGoesFirst);
    RUN_TEST(Deque_NoDuplicate);
    RUN_TEST(Deque_PushFrontReplaces);
    RUN_TEST(Deque_PopTimeout);
    RUN_TEST(Deque_Full);
    RUN_TEST(Deque_FourProducersFourConsumers);
    RUN_TEST(Deque_CloseWakesThreads);
}