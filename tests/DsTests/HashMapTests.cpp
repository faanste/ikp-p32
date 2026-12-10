#include "TestFramework.h"
#include "DataStructures/HashMap.h"

TEST(Map_InsertFindRemove) {
    HashMap<int> m;
    int a = 1, b = 2;
    ASSERT_TRUE(m.Insert(10, &a));
    ASSERT_TRUE(m.Insert(20, &b));
    ASSERT_TRUE(m.Find(10) == &a);
    ASSERT_TRUE(m.Find(20) == &b);
    ASSERT_TRUE(m.Remove(10) == &a);
    ASSERT_TRUE(m.Find(10) == NULL);
    ASSERT_EQ(m.Count(), 1);
}

TEST(Map_MissingAndDuplicate) {
    HashMap<int> m;
    int a = 1, b = 2;
    ASSERT_TRUE(m.Find(5) == NULL);     // ne postoji
    ASSERT_TRUE(m.Remove(5) == NULL);
    ASSERT_TRUE(m.Insert(5, &a));
    ASSERT_TRUE(!m.Insert(5, &b));      // duplikat
    ASSERT_TRUE(m.Find(5) == &a);
}

TEST(Map_Collisions) {
    // 1 bucket: svi kljucevi u istoj listi, lista je 5, 4, 3, 2, 1
    HashMap<int> m(1);
    int v[5];
    for (int i = 0; i < 5; i++) m.Insert(i + 1, &v[i]);
    ASSERT_TRUE(m.Remove(5) == &v[4]);   // sa pocetka
    ASSERT_TRUE(m.Remove(3) == &v[2]);   // iz sredine
    ASSERT_TRUE(m.Remove(1) == &v[0]);   // sa kraja
    ASSERT_TRUE(m.Find(2) == &v[1]);
    ASSERT_TRUE(m.Find(4) == &v[3]);
    ASSERT_EQ(m.Count(), 2);
}

static int values[10000];

TEST(Map_10000Keys) {
    HashMap<int> m;
    for (int i = 0; i < 10000; i++) ASSERT_TRUE(m.Insert(i, &values[i]));
    ASSERT_EQ(m.Count(), 10000);
    for (int i = 0; i < 10000; i++) ASSERT_TRUE(m.Find(i) == &values[i]);
}

TEST(Map_Rehash) {
    HashMap<int> m(3);
    for (int i = 0; i < 1000; i++) m.Insert(i, &values[i]);
    m.Rehash(211);
    ASSERT_EQ(m.Count(), 1000);
    for (int i = 0; i < 1000; i++) ASSERT_TRUE(m.Find(i) == &values[i]);
}

// prvi parametar (kljuc) nam ovde ne treba, zato nema ime
static void CountVisit(uint32_t, int* value, void* ctx) {
    (*value)++;            // svaki element broji koliko puta je posecen
    int* total = (int*)ctx;
    (*total)++;
}

TEST(Map_ForEach) {
    HashMap<int> m(7);
    for (int i = 0; i < 500; i++) {
        values[i] = 0;
        m.Insert(i, &values[i]);
    }
    int total = 0;
    m.ForEach(CountVisit, &total);
    ASSERT_EQ(total, 500);
    for (int i = 0; i < 500; i++) ASSERT_EQ(values[i], 1);   // svaki tacno jednom
}

void RunHashMapTests() {
    RUN_TEST(Map_InsertFindRemove);
    RUN_TEST(Map_MissingAndDuplicate);
    RUN_TEST(Map_Collisions);
    RUN_TEST(Map_10000Keys);
    RUN_TEST(Map_Rehash);
    RUN_TEST(Map_ForEach);
}