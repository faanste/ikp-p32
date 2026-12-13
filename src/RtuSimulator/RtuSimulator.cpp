#include "Options.h"
#include "Rtu.h"
#include "Common/Log.h"
#include "Common/Time.h"
#include "Net/WsaInit.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _DEBUG
#include <crtdbg.h>
#endif

static Event* g_shutdown = NULL;
static BOOL WINAPI ConsoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT || type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        if (g_shutdown) g_shutdown->Set();
        return TRUE;
    }
    return FALSE;
}

int main(int argc, char** argv) {
#ifdef _DEBUG
    _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_LEAK_CHECK_DF);
#endif
    SimulatorOptions o;
    if (!ParseOptions(argc, argv, &o)) { PrintUsage(); return 2; }
    WsaInit wsa;
    if (!wsa.Ok()) { Log("WsaInit nije uspeo.\n"); return 3; }
    Event shutdown;
    g_shutdown = &shutdown;
    if (!SetConsoleCtrlHandler(ConsoleHandler, TRUE)) { Log("Ne mogu da registrujem obradu Ctrl+C/Ctrl+Break.\n"); return 3; }
    Rtu** rtus = new Rtu*[o.count];
    bool ok = true;
    for (uint32_t i=0;i<o.count;++i) {
        RtuConfig c; c.id=(uint16_t)(o.firstId+i); c.port=(uint16_t)(o.basePort+i); c.analogCount=o.analogCount; c.digitalCount=o.digitalCount; c.rate=o.rate; c.bufferSize=o.bufferSize; c.maxEvents=o.maxEvents; c.stallAfter=o.stallAfter; c.stallMs=o.stallMs; c.burst=o.burst;
        rtus[i]=new Rtu(c,shutdown);
    }
    for (uint32_t i=0;i<o.count;++i) if (!rtus[i]->Start()) { ok=false; shutdown.Set(); break; }
    while (ok && !shutdown.Wait(2000)) {
        uint64_t generated=0,lost=0,overflows=0,acked=0,superseded=0,requests=0; uint32_t connected=0; bool invariant=true;
        for (uint32_t i=0;i<o.count;++i) { RtuStats s; rtus[i]->GetStats(&s); generated+=s.generated; lost+=s.lost; overflows+=s.overflows; acked+=s.acked; superseded+=s.superseded; requests+=s.requests; connected+=s.connected?1:0; invariant=invariant&&s.invariant;
            if (!o.summary) Log("RTU id=%u port=%u connected=%u generated=%llu lost=%llu overflows=%llu acked=%llu superseded=%llu requests=%llu ring=%u inflight=%u\n",rtus[i]->Id(),rtus[i]->Port(),s.connected?1:0,s.generated,s.lost,s.overflows,s.acked,s.superseded,s.requests,s.ringCount,s.inflightCount);
        }
        if (o.summary) Log("SUMMARY rtu=%u connected=%u generated=%llu lost=%llu overflows=%llu acked=%llu superseded=%llu requests=%llu invariant=%u\n",o.count,connected,generated,lost,overflows,acked,superseded,requests,invariant?1:0);
        if (!invariant) ok=false;
    }
    shutdown.Set();
    uint64_t joinStart=NowMonoMs();
    for (uint32_t i=0;i<o.count;++i) { uint64_t elapsed=NowMonoMs()-joinStart; uint32_t remain=elapsed>=5000?0:(uint32_t)(5000-elapsed); if (!rtus[i]->Join(remain)) { Log("RTU %u: nit nije zavrsila u roku od 5 s\n",rtus[i]->Id()); ok=false; } }
    uint64_t generated=0,lost=0,overflows=0,acked=0,superseded=0,requests=0; uint32_t connected=0; bool finalInvariant=true;
    for (uint32_t i=0;i<o.count;++i) { RtuStats s; rtus[i]->GetStats(&s); generated+=s.generated; lost+=s.lost; overflows+=s.overflows; acked+=s.acked; superseded+=s.superseded; requests+=s.requests; connected+=s.connected?1:0; if (!s.invariant) { ok=false; finalInvariant=false; }
        if (!o.summary) Log("FINAL RTU id=%u port=%u generated=%llu lost=%llu overflows=%llu acked=%llu superseded=%llu requests=%llu ring=%u inflight=%u invariant=%u\n",rtus[i]->Id(),rtus[i]->Port(),s.generated,s.lost,s.overflows,s.acked,s.superseded,s.requests,s.ringCount,s.inflightCount,s.invariant?1:0);
    }
    if (o.summary) Log("FINAL rtu=%u connected=%u generated=%llu lost=%llu overflows=%llu acked=%llu superseded=%llu requests=%llu invariant=%u\n",o.count,connected,generated,lost,overflows,acked,superseded,requests,finalInvariant?1:0);
    for (uint32_t i=0;i<o.count;++i) delete rtus[i];
    delete[] rtus;
    g_shutdown=NULL;
    SetConsoleCtrlHandler(ConsoleHandler,FALSE);
    return ok && finalInvariant ? 0 : 4;
}
