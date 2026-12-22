// OperatorClient.exe - operater koji prati stanje svih RTU-ova preko mastera (Faza 7).
// Primer: OperatorClient.exe --host 127.0.0.1 --port 21000
#include "ClientOptions.h"
#include "Client.h"
#include "Common/Log.h"
#include "Net/WsaInit.h"
#ifdef _DEBUG
#include <crtdbg.h>
#endif
static Event* g_shutdown = NULL;
// Ctrl+C, Ctrl+Break i zatvaranje prozora samo postavljaju shutdown.
static BOOL WINAPI ConsoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT ||
        type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        if (g_shutdown != NULL) g_shutdown->Set();
        return TRUE;
    }
    return FALSE;
}
int main(int argc, char** argv) {
#ifdef _DEBUG
    // Na kraju rada ispisuje curenje memorije u Output prozor (plan 8)
    _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_LEAK_CHECK_DF);
#endif
    ClientOptions o;
    if (!ParseClientOptions(argc, argv, &o)) {
        PrintClientUsage();
        return 2;
    }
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
    {
        Client client(o, shutdown);
        client.Run();
    }   // ovde se zatvara veza i brise tabela
    SetConsoleCtrlHandler(ConsoleHandler, FALSE);
    g_shutdown = NULL;
    return 0;
}
