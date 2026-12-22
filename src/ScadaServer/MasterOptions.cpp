#include "MasterOptions.h"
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

void PrintMasterUsage() {
    printf("Upotreba: ScadaServer [--rtu-count K] [--rtu-host H] [--rtu-base-port P] [--first-id N]\n");
    printf("                      [--analog A] [--digital D] [--workers W] [--event-ms T]\n");
    printf("                      [--integrity-ms T] [--timeout-ms T] [--op-port P]\n");
    printf("                      [--max-operators N] [--summary]\n");
}

bool ParseMasterOptions(int argc, char** argv, MasterOptions* o) {
    // podrazumevane vrednosti iz plana 6.1
    o->rtuCount = 1;
    o->rtuHost = "127.0.0.1";
    o->rtuBasePort = 20000;
    o->firstId = 1;
    o->analogCount = 20;
    o->digitalCount = 20;
    o->workers = 8;
    o->eventMs = 1000;
    o->integrityMs = 30000;
    o->timeoutMs = 2000;
    o->opPort = 21000;
    o->maxOperators = 16;
    o->summary = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--summary") == 0) {
            o->summary = true;
            continue;
        }
        if (strcmp(argv[i], "--rtu-host") == 0) {
            if (i + 1 >= argc) return false;
            o->rtuHost = argv[++i];
            continue;
        }

        uint32_t* target = NULL;
        if (strcmp(argv[i], "--rtu-count") == 0) target = &o->rtuCount;
        else if (strcmp(argv[i], "--rtu-base-port") == 0) target = &o->rtuBasePort;
        else if (strcmp(argv[i], "--first-id") == 0) target = &o->firstId;
        else if (strcmp(argv[i], "--analog") == 0) target = &o->analogCount;
        else if (strcmp(argv[i], "--digital") == 0) target = &o->digitalCount;
        else if (strcmp(argv[i], "--workers") == 0) target = &o->workers;
        else if (strcmp(argv[i], "--event-ms") == 0) target = &o->eventMs;
        else if (strcmp(argv[i], "--integrity-ms") == 0) target = &o->integrityMs;
        else if (strcmp(argv[i], "--timeout-ms") == 0) target = &o->timeoutMs;
        else if (strcmp(argv[i], "--op-port") == 0) target = &o->opPort;
        else if (strcmp(argv[i], "--max-operators") == 0) target = &o->maxOperators;
        else return false;  // nepoznat argument

        if (i + 1 >= argc || !ReadNumber(argv[++i], target)) return false;
    }

    // provera opsega (iste granice kao u simulatoru)
    if (o->rtuCount < 1 || o->rtuCount > 65535) return false;
    if (o->rtuBasePort < 1 || o->rtuBasePort > 65535) return false;
    if (o->rtuCount > 65536u - o->rtuBasePort) return false;   // poslednji port <= 65535
    if (o->firstId < 1 || o->firstId > 65535) return false;
    if (o->rtuCount > 65536u - o->firstId) return false;       // poslednji ID <= 65535
    if (o->digitalCount > 4000 || o->analogCount > 4000u - o->digitalCount) return false;
    if (o->analogCount + o->digitalCount == 0) return false;
    if (o->workers < 1 || o->workers > 64) return false;
    if (o->eventMs < 10 || o->integrityMs < 100 || o->timeoutMs < 100) return false;
    if (o->opPort < 1 || o->opPort > 65535) return false;
    if (o->maxOperators < 1 || o->maxOperators > 64) return false;
    return true;
}