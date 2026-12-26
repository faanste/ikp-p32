#pragma once
#include "Common/Sync.h"
#include "Common/Thread.h"
#include "Common/EventRecord.h"
#include "DataStructures/EventRing.h"
#include "Net/TcpListener.h"
#include "Protocol/Messages.h"
#include "Options.h"

// Kopija brojaca jednog RTU-a, za ispis.
struct RtuStats {
    uint64_t generated;       // napravljeni dogadjaji
    uint64_t lost;            // pregazeni jer je bafer bio pun
    uint64_t overflows;       // koliko puta se bafer prepunio
    uint64_t acked;           // master je potvrdio prijem
    uint64_t superseded;      // obrisani jer ih je zamenio integrity
    uint64_t requests;        // primljeni zahtevi
    uint32_t ringCount;       // neposlati dogadjaji
    uint32_t inflightCount;   // poslati, a nepotvrdjeni
    bool connected;           // master je povezan
    bool invariant;           // da li se brojaci slazu
};

// Jedan simulirani RTU. Ima dve niti: generator pravi promene tacaka,
// a server odgovara masteru. Zajednicke podatke stiti lock.
class Rtu {
public:
    Rtu(uint16_t id, uint16_t port, const SimulatorOptions& options, Event& shutdown);
    // Pre brisanja obe niti moraju da zavrse (Join).
    ~Rtu();

    // Otvara port i pokrece obe niti.
    bool Start();

    // Ceka obe niti, ukupno najvise timeoutMs.
    bool Join(uint32_t timeoutMs);

    // Kopira brojace pod lokotom.
    void GetStats(RtuStats* s);

    uint16_t Id();
    uint16_t Port();

private:
    static void GeneratorEntry(void* arg);
    static void ServerEntry(void* arg);

    // Generator
    void GeneratorLoop();
    void MakeEventLocked();

    // Server
    void ServerLoop();
    void ServeMaster(TcpConnection& conn);
    bool ShouldStall();
    bool HandleEventReq(TcpConnection& conn, uint32_t msgSeq);
    bool HandleIntegrityReq(TcpConnection& conn, uint32_t msgSeq);
    bool HandleAck(const uint8_t* payload, uint32_t len);

    uint16_t id;
    uint16_t port;
    SimulatorOptions opt;
    uint32_t pointCount;       // analogne + digitalne
    Event& shutdown;
    Thread generatorThread;
    Thread serverThread;
    TcpListener listener;

    CriticalSection lock;      // stiti sve ispod, do bafera servera
    PointRecord* points;       // trenutne vrednosti [pointCount]
    EventRing ring;            // dogadjaji koji jos nisu poslati
    EventRing inflight;        // poslati, cekaju ACK
    uint32_t nextSeq;
    uint32_t randomState;
    bool overflow;             // bafer se prepunio od poslednjeg integrity-ja
    bool connected;
    uint64_t generated;
    uint64_t lost;
    uint64_t overflows;
    uint64_t acked;
    uint64_t superseded;
    uint64_t requests;

    // Baferi koje koristi samo serverska nit, alocirani jednom
    PointRecord* pointsCopy;   // [pointCount]
    EventRecord* eventsCopy;   // [maxEvents]
    uint8_t* sendBuf;
    uint32_t sendBufSize;
};
