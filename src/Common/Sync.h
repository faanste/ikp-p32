#pragma once
#include "Common/Platform.h"

// Omotac oko CRITICAL_SECTION. Kopiranje je zabranjeno.
class CriticalSection {
public:
    CriticalSection();
    ~CriticalSection();
    // Ulazi u kriticnu sekciju (blokira dok je ne dobije).
    void Enter();
    // Izlazi iz kriticne sekcije.
    void Leave();
private:
    CriticalSection(const CriticalSection&) = delete;
    CriticalSection& operator=(const CriticalSection&) = delete;
    CRITICAL_SECTION m_cs;
};

// RAII: Enter u konstruktoru, Leave u destruktoru.
class ScopedLock {
public:
    explicit ScopedLock(CriticalSection& cs);
    ~ScopedLock();
private:
    ScopedLock(const ScopedLock&) = delete;
    ScopedLock& operator=(const ScopedLock&) = delete;
    CriticalSection& m_cs;
};

// Manual-reset event.
class Event {
public:
    Event();
    ~Event();
    // Postavlja event u signalizirano stanje.
    void Set();
    // Vraca event u nesignalizirano stanje.
    void Reset();
    // Ceka event. Vraca true ako je signaliziran, false na timeout.
    bool Wait(uint32_t timeoutMs);
    // Handle za WaitForMultipleObjects.
    HANDLE Handle() const;
private:
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    HANDLE m_h;
};

// Semafor (brojac). Vrednost = broj raspolozivih jedinica.
class Semaphore {
public:
    explicit Semaphore(uint32_t initial = 0);
    ~Semaphore();
    // Povecava brojac za n.
    void Release(uint32_t n = 1);
    // Ceka jedinicu. Vraca true ako je dobijena, false na timeout.
    bool Wait(uint32_t timeoutMs);
    // Handle za WaitForMultipleObjects.
    HANDLE Handle() const;
private:
    Semaphore(const Semaphore&) = delete;
    Semaphore& operator=(const Semaphore&) = delete;
    HANDLE m_h;
};
