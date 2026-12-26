#pragma once
#include <stdint.h>

// Podesavanja simulatora (RtuSimulator.exe), plan 5.1.
struct SimulatorOptions {
    uint32_t count;          // --count K: broj RTU-ova
    uint32_t basePort;       // --base-port P: RTU i slusa na portu P + i
    uint32_t firstId;        // --first-id N: RTU i ima ID N + i
    uint32_t analogCount;    // --analog A: analognih tacaka po RTU-u
    uint32_t digitalCount;   // --digital D: digitalnih tacaka po RTU-u
    uint32_t rate;           // --rate R: promena u sekundi po RTU-u
    uint32_t bufferSize;     // --buffer B: velicina kruznog bafera
    uint32_t maxEvents;      // --max-events M: najvise dogadjaja u jednom odgovoru
    uint32_t stallAfter;     // --stall-after N: na N-ti zahtev RTU cuti (0 = nikad)
    uint32_t stallMs;        // --stall-ms T: koliko dugo cuti
    uint32_t burst;          // --burst X: na svakih 20 s, 2 s radi X puta brze (0 = nikad)
    bool summary;            // --summary: ispisuje samo zbir
};

// Postavlja podrazumevane vrednosti i cita argumente komandne linije.
// Vraca false ako argument ne postoji ili vrednost nije ispravna.
bool ParseOptions(int argc, char** argv, SimulatorOptions* o);

// Ispisuje sintaksu komandne linije.
void PrintUsage();
