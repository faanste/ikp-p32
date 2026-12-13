#pragma once
#include <stdint.h>

/// @brief Podesavanja jednog procesa simulatora.
struct SimulatorOptions {
    uint32_t count, basePort, firstId, analogCount, digitalCount;
    uint32_t rate, bufferSize, maxEvents, stallAfter, stallMs, burst;
    bool summary;
};

/// @brief Postavlja podrazumevane vrednosti i cita argumente komandne linije.
bool ParseOptions(int argc, char** argv, SimulatorOptions* options);
/// @brief Ispisuje sintaksu komandne linije.
void PrintUsage();
