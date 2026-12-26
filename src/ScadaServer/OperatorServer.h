#pragma once
#include "Common/Platform.h"
#include "Common/Sync.h"
#include "Common/Thread.h"
#include "DataStructures/LinkedList.h"
#include "Net/TcpConnection.h"
#include "Net/TcpListener.h"
#include "Protocol/Messages.h"
#include "MasterOptions.h"
#include "RtuState.h"

// Jedan prijavljen operater. TK ga napravi, a posle ga koristi i brise samo TN.
struct Operator {
    uint32_t id;           // redni broj prijave, za ispis
    TcpConnection conn;
    bool needSnapshot;     // jos nije dobio ceo snimak
};

// Serverska strana za operatere (plan 7.2 i 7.3).
// TK prima prijave, TN na 1 s salje promene svim operaterima.
class OperatorServer {
public:
    // all je niz svih RTU-ova (vlasnik je Master).
    OperatorServer(const MasterOptions& options, RtuState** all, Event& shutdown);
    ~OperatorServer();

    // Otvara port za operatere i pokrece TK i TN.
    bool Start();

    // Ceka TK i TN najvise timeoutMs ukupno, pa zatvara veze ka operaterima.
    // Poziva se kad je shutdown vec postavljen.
    bool Stop(uint32_t timeoutMs);

private:
    static void AcceptEntry(void* arg);
    static void NotifyEntry(void* arg);
    static void AddToArray(Operator* op, void* ctx);

    // TK
    void AcceptLoop();
    bool AddOperator(Operator* op);

    // TN
    void NotifyLoop();
    void CollectChanges();
    bool SendToOperator(Operator* op);
    bool SendSnapshot(Operator* op);
    bool SendChanges(Operator* op);
    bool Send(Operator* op, uint8_t type, uint16_t rtuId, uint32_t len);
    void CopyOperators();
    void RemoveOperator(Operator* op);

    MasterOptions opt;
    RtuState** all;
    Event& shutdown;

    TcpListener listener;
    Thread acceptThread;            // TK
    Thread notifyThread;            // TN
    uint32_t nextId;                // samo TK

    CriticalSection opCs;           // stiti samo listu
    LinkedList<Operator*> list;

    // Sve ispod koristi samo TN. Baferi su alocirani jednom, na startu.
    Operator** current;             // kopija pokazivaca iz liste [maxOperators]
    uint32_t currentCount;
    ChangeRecord* changes;          // promene iz ovog kruga [K * (A + D)]
    uint32_t changeCount;
    PointRecord* points;            // tacke jednog RTU-a, za snimak [A + D]
    bool* lastOnline;               // stanje RTU-a u prethodnom krugu [K]
    bool* statusChanged;            // RTU je u ovom krugu promenio ONLINE/OFFLINE [K]
    uint8_t* sendBuf;               // MAX_PAYLOAD

    OperatorServer(const OperatorServer&) = delete;
    OperatorServer& operator=(const OperatorServer&) = delete;
};
