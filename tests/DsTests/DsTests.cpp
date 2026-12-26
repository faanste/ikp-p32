#include "TestFramework.h"
#include "Common/Sync.h"
#include "Common/Thread.h"
#include "Common/Time.h"
#include "Common/Log.h"

// testovi struktura su u posebnim fajlovima
void RunEventRingTests();
void RunJobDequeTests();
void RunHashMapTests();
void RunLinkedListTests();

static void SetEventFn(void* arg) { static_cast<Event*>(arg)->Set(); }

TEST(SemaphoreTimeout) {
    Semaphore s(0);
    uint64_t t0 = NowMonoMs();
    ASSERT_TRUE(!s.Wait(50));
    ASSERT_TRUE(NowMonoMs() - t0 >= 40);
    s.Release(1);
    ASSERT_TRUE(s.Wait(0));
}

TEST(ThreadSetsEvent) {
    Event e;
    Thread t;
    ASSERT_TRUE(t.Start(SetEventFn, &e));
    ASSERT_TRUE(e.Wait(1000));
    ASSERT_TRUE(t.Join(1000));
}

TEST(UnixTimeIsSane) {
    ASSERT_TRUE(NowUnixMs() > 1700000000000ULL);  // posle 2023.
    Log("Log radi\n");
}

int main() {
    RUN_TEST(SemaphoreTimeout);
    RUN_TEST(ThreadSetsEvent);
    RUN_TEST(UnixTimeIsSane);

    RunEventRingTests();
    RunJobDequeTests();
    RunHashMapTests();
    RunLinkedListTests();

    LogColor(tf::FailedTests() == 0 ? LOG_GREEN : LOG_RED, "Palih testova: %d\n", tf::FailedTests());
    return tf::FailedTests();
}