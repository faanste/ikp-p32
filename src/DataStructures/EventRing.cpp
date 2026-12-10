#include "DataStructures/EventRing.h"

EventRing::EventRing(uint32_t cap) {
    if (cap == 0) cap = 1;
    capacity = cap;
    items = new EventRecord[capacity];
    head = 0;
    count = 0;
}

EventRing::~EventRing() {
    delete[] items;
}

bool EventRing::Push(EventRecord e) {
    if (count == capacity) {
        // pun je: novi ide na mesto najstarijeg, a najstariji je sada sledeci
        items[head] = e;
        head = (head + 1) % capacity;
        return true;
    }
    uint32_t tail = (head + count) % capacity;  // prvo slobodno mesto
    items[tail] = e;
    count++;
    return false;
}

uint32_t EventRing::MoveTo(EventRing& dst, uint32_t max) {
    uint32_t moved = 0;
    while (moved < max && count > 0 && dst.count < dst.capacity) {
        // uzmi najstariji iz ovog bafera
        EventRecord e = items[head];
        head = (head + 1) % capacity;
        count--;
        // stavi ga na kraj dst (dst nije pun, pa nista ne gazimo)
        dst.Push(e);
        moved++;
    }
    return moved;
}

uint32_t EventRing::CopyTo(EventRecord* out, uint32_t max) {
    uint32_t n = 0;
    while (n < max && n < count) {
        out[n] = items[(head + n) % capacity];
        n++;
    }
    return n;
}

uint32_t EventRing::AckUpTo(uint32_t seq) {
    uint32_t removed = 0;
    while (count > 0 && items[head].seq <= seq) {
        head = (head + 1) % capacity;
        count--;
        removed++;
    }
    return removed;
}

uint32_t EventRing::Clear() {
    uint32_t old = count;
    head = 0;
    count = 0;
    return old;
}

uint32_t EventRing::Count() { return count; }
uint32_t EventRing::Capacity() { return capacity; }
uint32_t EventRing::Free() { return capacity - count; }
bool EventRing::IsEmpty() { return count == 0; }
bool EventRing::IsFull() { return count == capacity; }