#pragma once
#include "Common/Platform.h"
#include "Common/Sync.h"

// Vrste poslova
#define JOB_EVENT_POLL 1   // trazi nove dogadjaje (EVENT_REQ)
#define JOB_INTEGRITY  2   // trazi sve vrednosti (INTEGRITY_REQ)
#define JOB_RECONNECT  3   // ponovno povezivanje na RTU

// Jedan posao za radnu nit
struct Job {
    uint16_t rtuId;
    uint8_t  kind;   // JOB_EVENT_POLL, JOB_INTEGRITY ili JOB_RECONNECT
};

// Red poslova sa dva kraja. Najvise jedan posao po RTU-u.
// Sam se zakljucava (queue_cs), semafor broji koliko ima poslova,
// a closeEvent budi sve niti kad se program gasi.
class JobDeque {
public:
    JobDeque(uint32_t capacity);   // capacity = broj RTU-ova
    ~JobDeque();

    // Dodaje na kraj. Vraca false ako je red pun, zatvoren ili vec ima posao za taj RTU.
    bool PushBack(Job j);

    // Dodaje na pocetak (za integrity). Ako vec postoji posao za taj RTU, brise ga
    // jer ga integrity pokriva. Vraca false ako je red zatvoren ili pun.
    bool PushFront(Job j);

    // Uzima posao sa pocetka. Ceka najvise timeoutMs.
    // Vraca false ako je isteklo vreme ili je red zatvoren.
    bool Pop(Job* out, uint32_t timeoutMs);

    // Zatvara red i budi sve koji cekaju u Pop.
    void Close();

    uint32_t Count();

private:
    int FindRtu(uint16_t rtuId);   // pozicija posla za taj RTU od pocetka, ili -1
    void RemoveAt(int pos);        // brise posao na poziciji pos

    CriticalSection cs;     // queue_cs
    Semaphore sem;          // koliko poslova ima u redu
    Event closeEvent;       // postavlja se pri gasenju
    Job* items;
    uint32_t capacity;
    uint32_t head;
    uint32_t count;
    bool closed;
};