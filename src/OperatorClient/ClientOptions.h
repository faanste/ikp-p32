#pragma once
#include <stdint.h>

// Podesavanja operatera (OperatorClient.exe), plan 7.4.
struct ClientOptions {
    const char* host;   // --host H: adresa mastera
    uint32_t port;      // --port P: port za operatere na masteru
    bool summary;       // --summary: samo broj promena u sekundi
    bool noRead;        // --no-read: poveze se i ne cita (test sporog operatera)
};

// Postavlja podrazumevane vrednosti i cita argumente komandne linije.
// Vraca false ako argument ne postoji ili vrednost nije ispravna.
bool ParseClientOptions(int argc, char** argv, ClientOptions* o);

// Ispisuje sintaksu komandne linije.
void PrintClientUsage();
