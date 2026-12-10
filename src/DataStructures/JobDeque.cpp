#include "DataStructures/JobDeque.h"

JobDeque::JobDeque(uint32_t cap) : sem(0) {
    if (cap == 0) cap = 1;
    capacity = cap;
    items = new Job[capacity];
    head = 0;
    count = 0;
    closed = false;
}

JobDeque::~JobDeque() {
    delete[] items;
}

int JobDeque::FindRtu(uint16_t rtuId) {
    for (uint32_t i = 0; i < count; i++) {
        if (items[(head + i) % capacity].rtuId == rtuId) {
            return (int)i;
        }
    }
    return -1;
}

void JobDeque::RemoveAt(int pos) {
    // pomeri sve posle pos za jedno mesto unapred
    for (uint32_t i = (uint32_t)pos; i + 1 < count; i++) {
        items[(head + i) % capacity] = items[(head + i + 1) % capacity];
    }
    count--;
}

bool JobDeque::PushBack(Job j) {
    cs.Enter();
    if (closed || count == capacity || FindRtu(j.rtuId) != -1) {
        cs.Leave();
        return false;
    }
    items[(head + count) % capacity] = j;
    count++;
    cs.Leave();

    sem.Release(1);   // ima jedan posao vise
    return true;
}

bool JobDeque::PushFront(Job j) {
    bool newJob = true;   // da li se broj poslova povecao

    cs.Enter();
    if (closed) {
        cs.Leave();
        return false;
    }
    int pos = FindRtu(j.rtuId);
    if (pos != -1) {
        RemoveAt(pos);        // stari posao za taj RTU izbacujemo
        newJob = false;       // broj poslova ostaje isti
    }
    else if (count == capacity) {
        cs.Leave();
        return false;
    }
    head = (head + capacity - 1) % capacity;   // pomeri pocetak jedno mesto unazad
    items[head] = j;
    count++;
    cs.Leave();

    if (newJob) {
        sem.Release(1);
    }
    return true;
}

bool JobDeque::Pop(Job* out, uint32_t timeoutMs) {
    // closeEvent je prvi, pa ima prednost ako su oba signalizirana
    HANDLE handles[2];
    handles[0] = closeEvent.Handle();
    handles[1] = sem.Handle();

    DWORD result = WaitForMultipleObjects(2, handles, FALSE, timeoutMs);
    if (result != WAIT_OBJECT_0 + 1) {
        return false;   // zatvoren red ili timeout
    }

    cs.Enter();
    *out = items[head];
    head = (head + 1) % capacity;
    count--;
    cs.Leave();
    return true;
}

void JobDeque::Close() {
    cs.Enter();
    closed = true;
    cs.Leave();
    closeEvent.Set();
}

uint32_t JobDeque::Count() {
    cs.Enter();
    uint32_t n = count;
    cs.Leave();
    return n;
}