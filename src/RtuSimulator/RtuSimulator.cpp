// RtuSimulator.exe - simulira K udaljenih stanica (RTU) u jednom procesu (Faza 5).
// Primer: RtuSimulator.exe --count 3 --base-port 20000 --rate 10

#include "Options.h"
#include "Rtu.h"
#include "Common/Log.h"
#include "Common/Time.h"
#include "Net/WsaInit.h"
#include <string.h>
#include <crtdbg.h>

static const uint32_t PRINT_MS = 2000;
static const uint32_t STOP_TIMEOUT_MS = 5000;   // ukupno za Join svih niti

static Event* g_shutdown = NULL;

// Ctrl+C, Ctrl+Break i zatvaranje prozora samo postavljaju shutdown.
static BOOL WINAPI ConsoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT ||
        type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        if (g_shutdown != NULL) g_shutdown->Set();
        // Kad se zatvara prozor, Windows gasi proces cim se ova funkcija vrati,
        // pa cekamo da main uredno zavrsi (kad main zavrsi, prekida se i ovo cekanje).
        if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT) Sleep(5000);
        return TRUE;
    }
    return FALSE;
}

// Ispisuje brojace svih RTU-ova, a sa --summary samo zbir.
// Vraca false ako se brojaci nekog RTU-a ne slazu.
static bool PrintStats(Rtu** rtus, const SimulatorOptions& o, bool isFinal) {
    RtuStats sum;
    memset(&sum, 0, sizeof(sum));
    uint32_t connected = 0;
    bool ok = true;

    for (uint32_t i = 0; i < o.count; ++i) {
        RtuStats s;
        rtus[i]->GetStats(&s);
        sum.generated += s.generated;
        sum.lost += s.lost;
        sum.overflows += s.overflows;
        sum.acked += s.acked;
        sum.superseded += s.superseded;
        sum.requests += s.requests;
        if (s.connected) connected++;
        if (!s.invariant) ok = false;

        if (!o.summary) {
            WORD color = s.connected ? LOG_GREEN : LOG_YELLOW;
            if (isFinal) color = LOG_CYAN;
            LogColor(color, "%sRTU id=%u port=%u connected=%d\n",
                isFinal ? "FINAL " : "", rtus[i]->Id(), rtus[i]->Port(), s.connected ? 1 : 0);
            Log("  generated=%llu lost=%llu overflows=%llu acked=%llu superseded=%llu requests=%llu\n",
                s.generated, s.lost, s.overflows, s.acked, s.superseded, s.requests);
            Log("  ring=%u inflight=%u invariant=%d\n", s.ringCount, s.inflightCount, s.invariant ? 1 : 0);
        }
    }

    if (o.summary) {
        WORD color = connected == o.count ? LOG_GREEN : LOG_YELLOW;
        if (isFinal) color = LOG_CYAN;
        LogColor(color, "%s rtu=%u connected=%u\n", isFinal ? "FINAL" : "SUMMARY", o.count, connected);
        Log("  generated=%llu lost=%llu overflows=%llu acked=%llu superseded=%llu requests=%llu invariant=%d\n",
            sum.generated, sum.lost, sum.overflows, sum.acked, sum.superseded, sum.requests, ok ? 1 : 0);
    }
    return ok;
}

// Ceka sve niti, ukupno najvise STOP_TIMEOUT_MS. Vraca false ako neka nije zavrsila.
static bool JoinAll(Rtu** rtus, uint32_t count) {
    uint64_t start = NowMonoMs();
    bool ok = true;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t elapsed = NowMonoMs() - start;
        uint32_t left = elapsed >= STOP_TIMEOUT_MS ? 0 : (uint32_t)(STOP_TIMEOUT_MS - elapsed);
        if (!rtus[i]->Join(left)) {
            LogColor(LOG_RED, "RTU %u: nit nije zavrsila u roku od 5 s\n", rtus[i]->Id());
            ok = false;
        }
    }
    return ok;
}

static int Run(const SimulatorOptions& o) {
    WsaInit wsa;
    if (!wsa.Ok()) {
        LogColor(LOG_RED, "WsaInit nije uspeo.\n");
        return 3;
    }

    Event shutdown;
    g_shutdown = &shutdown;
    if (!SetConsoleCtrlHandler(ConsoleHandler, TRUE)) {
        LogColor(LOG_RED, "Ne mogu da registrujem obradu Ctrl+C/Ctrl+Break.\n");
        g_shutdown = NULL;
        return 3;
    }

    Rtu** rtus = new Rtu * [o.count];
    for (uint32_t i = 0; i < o.count; ++i) {
        rtus[i] = new Rtu((uint16_t)(o.firstId + i), (uint16_t)(o.basePort + i), o, shutdown);
    }

    bool ok = true;
    for (uint32_t i = 0; i < o.count && ok; ++i) ok = rtus[i]->Start();

    // main samo ispisuje, ceo posao rade niti RTU-ova
    while (ok && !shutdown.Wait(PRINT_MS)) ok = PrintStats(rtus, o, false);

    shutdown.Set();
    bool joined = JoinAll(rtus, o.count);
    if (!PrintStats(rtus, o, true)) ok = false;

    if (joined) {
        for (uint32_t i = 0; i < o.count; ++i) delete rtus[i];
        delete[] rtus;
    }
    // Ako neka nit jos radi, ona koristi ove objekte; bolje curenje nego pad.

    SetConsoleCtrlHandler(ConsoleHandler, FALSE);
    g_shutdown = NULL;
    return ok && joined ? 0 : 4;
}

int main(int argc, char** argv) {
    // Na kraju rada ispisuje curenje memorije u Output prozor
    _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_LEAK_CHECK_DF);
    SimulatorOptions o;
    if (!ParseOptions(argc, argv, &o)) {
        PrintUsage();
        return 2;
    }
    return Run(o);
}
