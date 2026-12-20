#pragma once
#include "Common/Platform.h"
#include "Common/Sync.h"
#include "Net/TcpConnection.h"

// Kvalitet tacke (isto kao u EventRecord i PointRecord)
const uint8_t QUALITY_GOOD = 0;
const uint8_t QUALITY_INVALID = 1;
const uint8_t QUALITY_COMM_LOST = 2;

// Poslednje poznato stanje jedne tacke na masteru.
struct MasterPoint {
    float    value;
    uint8_t  type;      // 0 = analogna, 1 = digitalna
    uint8_t  quality;   // QUALITY_...
    bool     dirty;     // promenjena od poslednjeg slanja operaterima (Faza 7)
    uint64_t timeMs;    // Unix vreme poslednje promene (sa RTU-a)
};

// Brojaci jednog RTU-a. Struktura postoji da bi TI mogao
// jednom dodelom da kopira sve brojace pod lokotom.
struct RtuCounters {
    uint64_t received;        // primljeni dogadjaji (bez duplikata)
    uint64_t duplicates;      // dogadjaji sa seq <= lastSeq (ponovo poslati)
    uint64_t gapLost;         // koliko seq brojeva je preskoceno (rupe)
    uint64_t timeouts;        // RTU nije odgovorio na vreme
    uint64_t disconnects;     // veza prekinuta (CLOSED / ERROR)
    uint64_t protocolErrors;  // neispravna poruka
    uint64_t connectFails;    // neuspeli pokusaji povezivanja
    uint64_t eventPolls;      // poslati EVENT_REQ
    uint64_t integrityPolls;  // uspesni integrity poll-ovi
    uint64_t ovfSeen;         // odgovori sa postavljenim OVF
    uint32_t rtuLost;         // poslednji lost koji je RTU javio
    uint64_t latSumMs;        // zbir kasnjenja RTU -> master od starta
    uint64_t latCount;        // broj izmerenih dogadjaja
    uint64_t latMaxMs;        // najvece kasnjenje od starta
    uint64_t ovfToIntMaxMs;   // najvece vreme od OVF-a do zavrsenog integrity-ja
};

// Stanje jednog RTU-a na masteru (plan 6.2).
// Pravilo: sve osim id, port, pointCount, conn i msgSeq se cita i menja samo pod cs.
// conn i msgSeq koristi samo TW koji trenutno drzi busy za ovaj RTU, pa im lokot ne treba.
struct RtuState {
    RtuState(uint16_t id, uint16_t port, uint32_t analogCount, uint32_t digitalCount);
    ~RtuState();

    // ne menjaju se posle starta, citaju se bez lokota
    uint16_t id;
    uint16_t port;
    uint32_t analogCount;
    uint32_t pointCount;

    // samo TW koji drzi busy
    TcpConnection conn;
    uint32_t msgSeq;          // brojac zahteva za polje msg_seq

    CriticalSection cs;       // stiti sve ispod

    MasterPoint* points;      // [analogCount + digitalCount]
    uint32_t lastSeq;         // poslednji primljeni seq
    bool online;              // veza je ziva
    bool busy;                // posao za ovaj RTU je u redu ili se izvrsava
    bool integrityDue;        // treba uraditi integrity cim moze

    uint64_t nextEventMs;     // rokovi za TR, NowMonoMs()
    uint64_t nextIntegrityMs;
    uint64_t reconnectAtMs;
    uint32_t backoffMs;       // 1000 -> 2000 -> 4000 -> 8000 -> 10000
    uint64_t ovfAtMs;         // kad je OVF prvi put vidjen (0 = nema OVF-a)

    RtuCounters c;

    // kasnjenje od poslednjeg ispisa TI (TI ih resetuje)
    uint64_t latSumIntervalMs;
    uint64_t latCountInterval;
    uint64_t latMaxIntervalMs;

    // Sve tacke dobijaju COMM_LOST i dirty = true. Poziva se pod cs.
    void MarkCommLostLocked();

private:
    RtuState(const RtuState&) = delete;
    RtuState& operator=(const RtuState&) = delete;
};