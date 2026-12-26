#include "Options.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Cita nenegativan ceo broj. Vraca false ako tekst nije broj.
static bool ReadNumber(const char* s, uint32_t* v) {
    if (s == NULL || *s == 0 || *s == '-') return false;
    char* end = NULL;
    unsigned long n = strtoul(s, &end, 10);
    if (*end != 0 || n > 0xFFFFFFFFUL) return false;
    *v = (uint32_t)n;
    return true;
}

void PrintUsage() {
    printf("Upotreba: RtuSimulator [--count K] [--base-port P] [--first-id N] [--analog A] [--digital D]\n");
    printf("                       [--rate R] [--buffer B] [--max-events M] [--stall-after N]\n");
    printf("                       [--stall-ms T] [--burst X] [--summary]\n");
}

bool ParseOptions(int argc, char** argv, SimulatorOptions* o) {
    o->count = 1;
    o->basePort = 20000;
    o->firstId = 1;
    o->analogCount = 20;
    o->digitalCount = 20;
    o->rate = 100;
    o->bufferSize = 1024;
    o->maxEvents = 500;
    o->stallAfter = 0;
    o->stallMs = 10000;
    o->burst = 0;
    o->summary = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--summary") == 0) {
            o->summary = true;
            continue;
        }

        uint32_t* target = NULL;
        if (strcmp(argv[i], "--count") == 0) target = &o->count;
        else if (strcmp(argv[i], "--base-port") == 0) target = &o->basePort;
        else if (strcmp(argv[i], "--first-id") == 0) target = &o->firstId;
        else if (strcmp(argv[i], "--analog") == 0) target = &o->analogCount;
        else if (strcmp(argv[i], "--digital") == 0) target = &o->digitalCount;
        else if (strcmp(argv[i], "--rate") == 0) target = &o->rate;
        else if (strcmp(argv[i], "--buffer") == 0) target = &o->bufferSize;
        else if (strcmp(argv[i], "--max-events") == 0) target = &o->maxEvents;
        else if (strcmp(argv[i], "--stall-after") == 0) target = &o->stallAfter;
        else if (strcmp(argv[i], "--stall-ms") == 0) target = &o->stallMs;
        else if (strcmp(argv[i], "--burst") == 0) target = &o->burst;
        else return false;   // nepoznat argument

        if (i + 1 >= argc || !ReadNumber(argv[++i], target)) return false;
    }

    // provera opsega (iste granice kao na masteru)
    if (o->count < 1 || o->count > 65535) return false;
    if (o->basePort < 1 || o->basePort > 65535) return false;
    if (o->count > 65536u - o->basePort) return false;   // poslednji port <= 65535
    if (o->firstId < 1 || o->firstId > 65535) return false;
    if (o->count > 65536u - o->firstId) return false;    // poslednji ID <= 65535
    if (o->digitalCount > 4000 || o->analogCount > 4000u - o->digitalCount) return false;
    if (o->maxEvents < 1 || o->maxEvents > 3276) return false;   // toliko staje u jednu poruku
    if (o->bufferSize < 1) return false;
    if (o->burst != 0 && o->rate > 0xFFFFFFFFu / o->burst) return false;   // rate * burst staje u 32 bita
    return true;
}
