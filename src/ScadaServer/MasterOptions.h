#pragma once
#include <stdint.h>

// Podesavanja mastera (ScadaServer.exe), plan 6.1.
struct MasterOptions {
    uint32_t rtuCount;       // --rtu-count K: koliko RTU-ova master proziva
    const char* rtuHost;     // --rtu-host H: adresa simulatora
    uint32_t rtuBasePort;    // --rtu-base-port P: RTU i je na portu P + i
    uint32_t firstId;        // --first-id N: RTU i ima ID N + i
    uint32_t analogCount;    // --analog A: analognih tacaka po RTU-u
    uint32_t digitalCount;   // --digital D: digitalnih tacaka po RTU-u
    uint32_t workers;        // --workers W: broj TW niti
    uint32_t eventMs;        // --event-ms: period event poll-a
    uint32_t integrityMs;    // --integrity-ms: period integrity poll-a
    uint32_t timeoutMs;      // --timeout-ms: koliko se ceka odgovor RTU-a
    uint32_t opPort;         // --op-port: port za operatere (Faza 7)
    uint32_t maxOperators;   // --max-operators: najvise operatera (Faza 7)
    bool summary;            // --summary: TI ispisuje samo zbir
};

// Postavlja podrazumevane vrednosti i cita argumente komandne linije.
// Vraca false ako argument ne postoji ili vrednost nije ispravna.
bool ParseMasterOptions(int argc, char** argv, MasterOptions* o);

// Ispisuje sintaksu komandne linije.
void PrintMasterUsage();