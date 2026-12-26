#include "ClientOptions.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void PrintClientUsage() {
    printf("Upotreba: OperatorClient [--host H] [--port P] [--summary] [--no-read]\n");
}

bool ParseClientOptions(int argc, char** argv, ClientOptions* o) {
    o->host = "127.0.0.1";
    o->port = 21000;
    o->summary = false;
    o->noRead = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--summary") == 0) {
            o->summary = true;
        }
        else if (strcmp(argv[i], "--no-read") == 0) {
            o->noRead = true;
        }
        else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc) {
            o->host = argv[++i];
        }
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            char* end = NULL;
            unsigned long n = strtoul(argv[++i], &end, 10);
            if (*end != 0 || n < 1 || n > 65535) return false;
            o->port = (uint32_t)n;
        }
        else {
            return false;   // nepoznat argument ili fali vrednost
        }
    }
    return true;
}
