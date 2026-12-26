#pragma once
#include "Common/Platform.h"
#include "Common/Sync.h"
#include "DataStructures/HashMap.h"
#include "Net/TcpConnection.h"
#include "Protocol/Messages.h"
#include "ClientOptions.h"

// Stanje jednog RTU-a kako ga vidi operater.
struct RtuView {
    bool online;
    uint16_t pointCount;
    PointRecord* points;   // [pointCount], indeks = pointId
};

// Operater (plan 7.4): prima snimak i promene od mastera i ispisuje stanje.
// Sve radi jedna nit (TO = main), pa tabeli ne treba lokot.
class Client {
public:
    Client(const ClientOptions& options, Event& shutdown);
    ~Client();

    // Glavna petlja, radi dok se ne postavi shutdown.
    void Run();

private:
    bool ConnectToMaster();
    void Disconnect(const char* reason);
    void ReceiveOne();
    bool HandleSnapshot(const MsgHeader& h);
    bool HandleChanges(const MsgHeader& h);
    bool HandleStatus(const MsgHeader& h);
    void ClearTable();
    void PrintIfDue();
    void PrintRtu(uint32_t id, RtuView* v);

    static void DeleteView(uint32_t id, RtuView* v, void* ctx);
    static void CountOnline(uint32_t id, RtuView* v, void* ctx);
    static void PrintView(uint32_t id, RtuView* v, void* ctx);

    ClientOptions opt;
    Event& shutdown;
    TcpConnection conn;
    HashMap<RtuView>* table;    // RTU po ID-u
    uint8_t* recvBuf;           // MAX_PAYLOAD
    ChangeRecord* changes;      // MAX_CHANGES
    uint64_t lastPrintMs;
    uint64_t totalChanges;      // od starta
    uint64_t printedChanges;    // totalChanges u prethodnom ispisu

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
};
