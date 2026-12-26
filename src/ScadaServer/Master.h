#pragma once
#include "Common/Platform.h"
#include "Common/Sync.h"
#include "Common/Thread.h"
#include "Common/EventRecord.h"
#include "DataStructures/JobDeque.h"
#include "DataStructures/HashMap.h"
#include "Protocol/Messages.h"
#include "MasterOptions.h"
#include "RtuState.h"
#include "OperatorServer.h"

// Master: proziva K RTU-ova (plan, Faza 6).
// Niti: TR (tajmer), W x TW (radne niti), TI (ispis), TK i TN (operateri, Faza 7).
// Ukupno sa main-om W + 5.
class Master {
public:
    // Pravi K RtuState objekata, mapu i red poslova. Niti jos ne radi.
    Master(const MasterOptions& options, Event& shutdown);
    // Brise RTU objekte. Pre toga obavezno Stop().
    ~Master();

    // Pokrece TR, TW i TI. Vraca false ako neka nit nije pokrenuta.
    bool Start();

    // Gasenje (plan 8.1): ceka TR, zatvara red, ceka TW i TI (ukupno najvise 5 s),
    // zatvara sve veze ka RTU-ovima. Poziva se kad je shutdown vec postavljen.
    // Vraca false ako neka nit nije zavrsila u roku.
    bool Stop();

    // Konacni ispis zbira brojaca (kao --summary) i FINAL linija po RTU-u.
    void PrintFinal();

private:
    // Podaci jedne radne niti. Baferi su alocirani jednom, na startu.
    struct Worker {
        Master* master;
        uint32_t index;
        uint8_t* recvBuf;        // MAX_PAYLOAD
        EventRecord* events;     // MAX_EVENTS_PER_RESP
        PointRecord* points;     // MAX_POINTS
        Thread thread;
    };

    // Zasto je veza pala, za brojace i ispis
    enum FailKind { FAIL_TIMEOUT, FAIL_DISCONNECT, FAIL_PROTOCOL };

    static void TimerEntry(void* arg);
    static void WorkerEntry(void* arg);
    static void PrinterEntry(void* arg);

    // TR
    void TimerLoop();
    void ScheduleRtu(RtuState* rtu, uint64_t now);

    // TW
    void WorkerLoop(Worker* w);
    void DoReconnect(Worker* w, RtuState* rtu);
    bool DoIntegrity(Worker* w, RtuState* rtu);
    bool DoEventPoll(Worker* w, RtuState* rtu);
    bool RequestSnapshot(Worker* w, RtuState* rtu, uint32_t* snapSeq);
    bool RequestEvents(Worker* w, RtuState* rtu, MsgHeader* resp, uint16_t* count, uint32_t* lost);
    bool Request(Worker* w, RtuState* rtu, uint8_t reqType, uint8_t respType, MsgHeader* resp);
    bool SendAck(RtuState* rtu, uint32_t lastSeq);
    void FailNet(RtuState* rtu, NetResult r, const char* when);
    void GoOffline(RtuState* rtu, FailKind kind, const char* reason);
    void FinishJob(RtuState* rtu);

    // TI
    void PrinterLoop();
    void PrintOnce(uint64_t intervalMs);
    void PrintPoints(RtuState* rtu);

    MasterOptions opt;
    Event& shutdown;
    RtuState** all;               // svi RTU-ovi redom (za obilazak)
    HashMap<RtuState> map;        // RTU po ID-u (posle starta se ne menja, Find bez lokota)
    JobDeque queue;               // red poslova, kapacitet K
    Worker* workers;
    uint32_t workersStarted;
    Thread timerThread;
    Thread printerThread;
    OperatorServer* operatorServer;   // niti TK i TN (Faza 7)
    MasterPoint* printPoints;     // bafer za TI, kopija tacaka jednog RTU-a
    uint64_t startMs;
    uint64_t lastReceivedTotal;   // za racunanje dogadjaja u sekundi (samo TI)
    bool threadsHung;             // neka nit nije zavrsila: objekti se ne brisu
};