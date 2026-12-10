#include "TestFramework.h"
#include "DataStructures/LinkedList.h"

// ForEach upisuje elemente redom u niz, da mozemo da proverimo redosled
struct ListContent {
    int values[10];
    int n;
};

static void Collect(int value, void* ctx) {
    ListContent* c = (ListContent*)ctx;
    c->values[c->n] = value;
    c->n++;
}

TEST(List_Empty) {
    LinkedList<int> l;
    ASSERT_EQ(l.Count(), 0);
    ASSERT_TRUE(!l.Remove(1));
}

TEST(List_Remove) {
    LinkedList<int> l;
    for (int i = 1; i <= 5; i++) l.PushFront(i);   // lista: 5 4 3 2 1
    ASSERT_TRUE(l.Remove(5));    // sa pocetka
    ASSERT_TRUE(l.Remove(3));    // iz sredine
    ASSERT_TRUE(l.Remove(1));    // sa kraja
    ASSERT_TRUE(!l.Remove(99));  // ne postoji

    ListContent c;
    c.n = 0;
    l.ForEach(Collect, &c);
    ASSERT_EQ(c.n, 2);
    ASSERT_EQ(c.values[0], 4);
    ASSERT_EQ(c.values[1], 2);
    ASSERT_EQ(l.Count(), 2);
}

void RunLinkedListTests() {
    RUN_TEST(List_Empty);
    RUN_TEST(List_Remove);
}