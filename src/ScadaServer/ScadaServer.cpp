// ScadaServer.exe - master koji proziva K RTU-ova (Faza 6).
// Primer: ScadaServer.exe --rtu-count 3 --rtu-base-port 20000   (uz RtuSimulator.exe --count 3)

#include "MasterOptions.h"
#include "Master.h"
#include "Common/Log.h"
#include "Net/WsaInit.h"
#ifdef _DEBUG
#include <crtdbg.h>
#endif

static Event* g_shutdown = NULL;

// Ctrl+C, Ctrl+Break i zatvaranje prozora samo postavljaju g_shutdown (plan 8.1).
static BOOL WINAPI ConsoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT ||
        type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        if (g_shutdown != NULL) g_shutdown->Set();
        return TRUE;
    }
    return FALSE;
}

static int Run(const MasterOptions& o) {
    WsaInit wsa;
    if (!wsa.Ok()) {
        Log("WsaInit nije uspeo.\n");
        return 3;
    }

    Event shutdown;
    g_shutdown = &shutdown;
    if (!SetConsoleCtrlHandler(ConsoleHandler, TRUE)) {
        Log("Ne mogu da registrujem obradu Ctrl+C/Ctrl+Break.\n");
        g_shutdown = NULL;
        return 3;
    }

    int exitCode = 0;
    {
        Master master(o, shutdown);
        if (master.Start()) {
            // main samo ceka gasenje; ceo posao rade TR, TW i TI
            shutdown.Wait(INFINITE);
            Log("Gasenje mastera...\n");
        }
        else {
            exitCode = 4;
        }
        if (!master.Stop()) exitCode = 4;
        master.PrintFinal();
    }   // ovde se brisu RtuState objekti, mapa i red

    SetConsoleCtrlHandler(ConsoleHandler, FALSE);
    g_shutdown = NULL;
    return exitCode;
}

int main(int argc, char** argv) {
#ifdef _DEBUG
    // Na kraju rada ispisuje curenje memorije u Output prozor (plan 8)
    _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_LEAK_CHECK_DF);
#endif
    MasterOptions o;
    if (!ParseMasterOptions(argc, argv, &o)) {
        PrintMasterUsage();
        return 2;
    }
    return Run(o);
}