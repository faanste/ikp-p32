#pragma once
#include "Common/Sync.h"
#include "Common/Thread.h"
#include "Common/EventRecord.h"
#include "DataStructures/EventRing.h"
#include "Net/TcpListener.h"
#include "Protocol/Messages.h"

/// @brief Podesavanja i trenutno stanje jednog RTU-a.
struct RtuConfig { uint16_t id, port; uint32_t analogCount, digitalCount, rate, bufferSize, maxEvents, stallAfter, stallMs, burst; };
/// @brief Bezbedna kopija brojaca i popunjenosti RTU-a.
struct RtuStats { uint64_t generated, lost, overflows, acked, superseded, requests; uint32_t ringCount, inflightCount; bool connected, invariant; };

/// @brief Simulira generator promena i serversku vezu jednog RTU-a.
class Rtu {
public:
    /// @brief Kreira RTU i njegove trajne bafere.
    Rtu(const RtuConfig& config, Event& shutdown);
    /// @brief Zatvara resurse RTU-a nakon zaustavljanja niti.
    ~Rtu();
    /// @brief Otvara port i pokrece generator i serversku nit.
    bool Start();
    /// @brief Ceka obe niti u okviru timeout-a.
    bool Join(uint32_t timeoutMs);
    /// @brief Kopira brojace pod lokotom.
    void GetStats(RtuStats* stats);
    /// @brief Vraca ID RTU-a.
    uint16_t Id() const;
    /// @brief Vraca port RTU-a.
    uint16_t Port() const;
private:
    static void GeneratorEntry(void* arg);
    static void ServerEntry(void* arg);
    void Generator();
    void Server();
    bool InvariantLocked();
    RtuConfig cfg;
    Event& shutdown;
    CriticalSection lock;
    Thread generatorThread, serverThread;
    TcpListener listener;
    PointRecord* points;
    PointRecord* pointSnapshot;
    EventRecord* inflightCopy;
    uint8_t* eventPayload;
    uint8_t* integrityPayload;
    EventRing ring, inflight;
    uint32_t nextSeq, randomState;
    uint64_t generated, lost, overflows, acked, superseded, requests;
    bool overflow, connected, started;
};
