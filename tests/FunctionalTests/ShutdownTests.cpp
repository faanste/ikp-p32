// Testovi gasenja (plan 8.3). Svaki program se pokrece kao poseban proces, a gasi se
// sa Ctrl+Break, isto kao kad korisnik pritisne Ctrl+C. Izlaz programa ide u
// shutdown_logs\*.log, pa se posle gasenja proverava i ispis.
#include "ShutdownTests.h"
#include "Common/Platform.h"
#include "Common/Log.h"
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t STOP_WAIT_MS = 7000;    // posle ovoga proces se smatra zaglavljenim
static const DWORD NOT_EXITED = 999;
static const char* LOG_DIR = "shutdown_logs";

static char g_binDir[MAX_PATH];               // folder u kom je FunctionalTests.exe
static int g_fails = 0;

static void Check(bool ok, const char* what) {
    if (ok) {
        LogColor(LOG_GREEN, "  [ OK ] %s\n", what);
    }
    else {
        LogColor(LOG_RED, "  [FAIL] %s\n", what);
        g_fails++;
    }
}

// Jedan pokrenut program (simulator, master ili operater).
class Proc {
public:
    Proc() {
        process = NULL;
        pid = 0;
        stopMs = 0;
        exitCode = NOT_EXITED;
        logPath[0] = 0;
    }

    // Ako je test prekinut, proces ne sme da ostane pokrenut.
    ~Proc() {
        if (process != NULL) {
            TerminateProcess(process, 1);
            CloseHandle(process);
        }
    }

    bool Start(const char* exe, const char* args, const char* logName) {
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = NULL;
        sa.bInheritHandle = TRUE;
        snprintf(logPath, sizeof(logPath), "%s\\%s.log", LOG_DIR, logName);
        HANDLE log = CreateFileA(logPath, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, NULL);
        if (log == INVALID_HANDLE_VALUE) return false;

        char path[MAX_PATH + 64];
        char command[1024];
        snprintf(path, sizeof(path), "%s%s", g_binDir, exe);
        snprintf(command, sizeof(command), "\"%s\" %s", path, args);

        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = log;
        si.hStdError = log;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        // nova grupa procesa: Ctrl+Break tada stize samo tom procesu
        BOOL ok = CreateProcessA(path, command, NULL, NULL, TRUE, CREATE_NEW_PROCESS_GROUP, NULL, NULL, &si, &pi);
        CloseHandle(log);   // dete ima svoju kopiju
        if (!ok) {
            LogColor(LOG_RED, "  ne mogu da pokrenem %s (greska %lu)\n", path, GetLastError());
            return false;
        }
        CloseHandle(pi.hThread);
        process = pi.hProcess;
        pid = pi.dwProcessId;
        return true;
    }

    bool Running() {
        return process != NULL && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }

    // Salje Ctrl+Break i meri koliko je trebalo da se proces ugasi.
    void Stop() {
        if (process == NULL) return;
        ULONGLONG t0 = GetTickCount64();
        GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pid);
        if (WaitForSingleObject(process, STOP_WAIT_MS) == WAIT_OBJECT_0) {
            GetExitCodeProcess(process, &exitCode);
        }
        else {
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 2000);
            exitCode = NOT_EXITED;
        }
        stopMs = (uint32_t)(GetTickCount64() - t0);
        CloseHandle(process);
        process = NULL;
    }

    // Da li se tekst pojavljuje u izlazu programa.
    bool LogHas(const char* text) {
        HANDLE f = CreateFileA(logPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return false;
        DWORD size = GetFileSize(f, NULL);
        char* data = new char[(size_t)size + 1];
        DWORD n = 0;
        if (!ReadFile(f, data, size, &n, NULL)) n = 0;
        data[n] = 0;
        CloseHandle(f);
        bool found = strstr(data, text) != NULL;
        delete[] data;
        return found;
    }

    uint32_t Handles() {
        DWORD n = 0;
        if (process == NULL || !GetProcessHandleCount(process, &n)) return 0;
        return n;
    }

    uint32_t Threads() {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) return 0;
        THREADENTRY32 e;
        e.dwSize = sizeof(e);
        uint32_t n = 0;
        for (BOOL more = Thread32First(snap, &e); more; more = Thread32Next(snap, &e)) {
            if (e.th32OwnerProcessID == pid) n++;
        }
        CloseHandle(snap);
        return n;
    }

    DWORD Pid() { return pid; }
    DWORD ExitCode() { return exitCode; }
    uint32_t StopMs() { return stopMs; }

private:
    Proc(const Proc&) = delete;
    Proc& operator=(const Proc&) = delete;

    HANDLE process;
    DWORD pid;
    DWORD exitCode;
    uint32_t stopMs;
    char logPath[MAX_PATH];
};

// Gasi program i proverava izlazni kod, vreme gasenja i curenje (Debug ispis).
static void StopAndCheck(Proc& p, const char* name, uint32_t limitMs) {
    bool wasRunning = p.Running();
    p.Stop();
    char text[200];
    snprintf(text, sizeof(text), "%s: radio do kraja, izlazni kod %lu, ugasen za %u ms (granica %u ms)",
        name, p.ExitCode(), p.StopMs(), limitMs);
    Check(wasRunning && p.ExitCode() == 0 && p.StopMs() < limitMs, text);
    snprintf(text, sizeof(text), "%s: nema curenja memorije i nema niti koja visi", name);
    Check(!p.LogHas("Detected memory leaks") && !p.LogHas("nije zavrsila") && !p.LogHas("INVARIANT FAIL"), text);
}

// ------------------------------------------------------------------------
// Scenariji 1-4
// ------------------------------------------------------------------------

static void Scenario1() {
    LogColor(LOG_CYAN, "\nScenario 1: K = 100, gasenje tokom rada\n");
    Proc sim, master, op;
    Check(sim.Start("RtuSimulator.exe", "--count 100 --rate 100 --base-port 23000 --summary", "s1_sim"), "simulator pokrenut");
    Sleep(1000);
    Check(master.Start("ScadaServer.exe", "--rtu-count 100 --rtu-base-port 23000 --op-port 24001 --summary", "s1_master"), "master pokrenut");
    Sleep(1000);
    Check(op.Start("OperatorClient.exe", "--port 24001 --summary", "s1_operator"), "operater pokrenut");
    Sleep(10000);
    StopAndCheck(master, "master", 3000);
    StopAndCheck(op, "operater", 3000);
    StopAndCheck(sim, "simulator", 3000);
}

static void Scenario2() {
    LogColor(LOG_CYAN, "\nScenario 2: svi RTU-ovi OFFLINE (simulator ne radi)\n");
    Proc master;
    Check(master.Start("ScadaServer.exe", "--rtu-count 100 --rtu-base-port 23200 --op-port 24002 --summary", "s2_master"), "master pokrenut");
    Sleep(8000);
    StopAndCheck(master, "master", 1000);
}

static void Scenario3() {
    LogColor(LOG_CYAN, "\nScenario 3: RTU cuti, TW ceka odgovor\n");
    Proc sim, master;
    // 5. zahtev stize posle ~4 s, a gasimo posle 5 s: TW tada jos ceka odgovor
    Check(sim.Start("RtuSimulator.exe", "--count 1 --base-port 23300 --stall-after 5 --stall-ms 10000 --summary", "s3_sim"), "simulator pokrenut");
    Sleep(500);
    Check(master.Start("ScadaServer.exe", "--rtu-count 1 --rtu-base-port 23300 --op-port 24003 --summary", "s3_master"), "master pokrenut");
    Sleep(5000);
    StopAndCheck(master, "master", 3000);
    StopAndCheck(sim, "simulator", 3000);
}

static void Scenario4() {
    LogColor(LOG_CYAN, "\nScenario 4: gasenje mastera sa 3 povezana operatera\n");
    Proc sim, master, op[3];
    Check(sim.Start("RtuSimulator.exe", "--count 3 --rate 10 --base-port 23400 --summary", "s4_sim"), "simulator pokrenut");
    Sleep(500);
    Check(master.Start("ScadaServer.exe", "--rtu-count 3 --rtu-base-port 23400 --op-port 24004 --summary", "s4_master"), "master pokrenut");
    Sleep(1000);
    const char* logs[3] = { "s4_operator1", "s4_operator2", "s4_operator3" };
    for (int i = 0; i < 3; ++i) Check(op[i].Start("OperatorClient.exe", "--port 24004 --summary", logs[i]), "operater pokrenut");
    Sleep(8000);
    StopAndCheck(master, "master", 3000);
    Sleep(4000);
    for (int i = 0; i < 3; ++i) {
        Check(op[i].Running(), "operater nije pao posle gasenja mastera");
        Check(op[i].LogHas("Veza sa masterom prekinuta"), "operater vidi da je veza pukla");
        Check(op[i].LogHas("nije dostupan"), "operater pokusava ponovo");
        StopAndCheck(op[i], "operater", 3000);
    }
    StopAndCheck(sim, "simulator", 3000);
}

// ------------------------------------------------------------------------
// Scenario 5: N x start/stop
// ------------------------------------------------------------------------

struct Range {
    uint32_t min;
    uint32_t max;
};

static void Add(Range& r, uint32_t v) {
    if (v < r.min) r.min = v;
    if (v > r.max) r.max = v;
}

static void StartStop(uint32_t times) {
    // Windows ume sam da doda par pomocnih niti i handle-ova, pa dozvoljavamo mali razmak
    static const uint32_t THREAD_SLACK = 4;
    static const uint32_t HANDLE_SLACK = 15;
    static const char* names[3] = { "simulator", "master", "operater" };
    static const char* exes[3] = { "RtuSimulator.exe", "ScadaServer.exe", "OperatorClient.exe" };
    static const char* args[3] = {
        "--count 10 --rate 100 --base-port 23500 --summary",
        "--rtu-count 10 --rtu-base-port 23500 --op-port 24005 --summary",
        "--port 24005 --summary"
    };
    Range handles[3], threads[3];
    for (int i = 0; i < 3; ++i) {
        handles[i].min = threads[i].min = 0xFFFFFFFFu;
        handles[i].max = threads[i].max = 0;
    }

    LogColor(LOG_CYAN, "\nScenario 5: %u x start/stop\n", times);
    for (uint32_t run = 1; run <= times; ++run) {
        Proc p[3];
        for (int i = 0; i < 3; ++i) {
            char log[64];
            snprintf(log, sizeof(log), "s5_%02u_%s", run, names[i]);
            if (!p[i].Start(exes[i], args[i], log)) {
                Check(false, "pokretanje programa");
                return;
            }
            Sleep(500);
        }
        Sleep(10000);
        for (int i = 0; i < 3; ++i) {
            uint32_t h = p[i].Handles();
            uint32_t t = p[i].Threads();
            Add(handles[i], h);
            Add(threads[i], t);
            Log("  %2u %-9s handles=%u threads=%u\n", run, names[i], h, t);
        }
        // master prvi, dok su operater i simulator jos povezani
        StopAndCheck(p[1], names[1], 3000);
        StopAndCheck(p[2], names[2], 3000);
        StopAndCheck(p[0], names[0], 3000);
    }

    LogColor(LOG_CYAN, "\nHandle i Thread Count na %u pokretanja (min..max):\n", times);
    for (int i = 0; i < 3; ++i) {
        Log("  %-9s handles %u..%u  threads %u..%u\n", names[i],
            handles[i].min, handles[i].max, threads[i].min, threads[i].max);
        Check(handles[i].max - handles[i].min <= HANDLE_SLACK && threads[i].max - threads[i].min <= THREAD_SLACK,
            "Handle Count i Thread Count stabilni");
    }
}

// ------------------------------------------------------------------------
// Scenario 6: duzi rad, performance counter-i i UMDH
// ------------------------------------------------------------------------

// Pokrece komandu i vraca handle procesa, ili NULL.
static HANDLE RunCommand(char* command) {
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessA(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return NULL;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

// Ceka komandu najvise timeoutMs. Vraca true ako je zavrsila sa kodom 0.
static bool WaitCommand(HANDLE process, uint32_t timeoutMs) {
    if (process == NULL) return false;
    DWORD code = 1;
    if (WaitForSingleObject(process, timeoutMs) == WAIT_OBJECT_0) GetExitCodeProcess(process, &code);
    else TerminateProcess(process, 1);
    CloseHandle(process);
    return code == 0;
}

static bool RunAndWait(char* command) {
    return WaitCommand(RunCommand(command), 120000);
}

// umdh -p:PID -f:docs\merenja\umdh_<faza>_<ime>.txt
static void Snapshot(const char* umdh, const char* phase, const char* name, DWORD pid) {
    char command[1024];
    snprintf(command, sizeof(command), "\"%s\" -p:%lu -f:docs\\merenja\\umdh_%s_%s.txt", umdh, pid, phase, name);
    char what[128];
    snprintf(what, sizeof(what), "UMDH snimak %s za %s", phase, name);
    Check(RunAndWait(command), what);
}

static void Soak(uint32_t minutes, bool useUmdh) {
    static const uint32_t WARMUP_MS = 60000;
    static const char* names[3] = { "RtuSimulator", "ScadaServer", "OperatorClient" };
    static const char* args[3] = {
        "--count 10 --rate 100 --base-port 23600 --summary",
        "--rtu-count 10 --rtu-base-port 23600 --op-port 24006 --summary",
        "--port 24006 --summary"
    };

    char umdh[MAX_PATH];
    if (GetEnvironmentVariableA("UMDH_EXE", umdh, MAX_PATH) == 0) snprintf(umdh, sizeof(umdh), "umdh.exe");
    CreateDirectoryA("docs", NULL);
    CreateDirectoryA("docs\\merenja", NULL);

    LogColor(LOG_CYAN, "\nScenario 6: %u min rada%s\n", minutes, useUmdh ? " sa UMDH" : "");
    Proc p[3];
    for (int i = 0; i < 3; ++i) {
        char exe[64];
        char log[64];
        snprintf(exe, sizeof(exe), "%s.exe", names[i]);
        snprintf(log, sizeof(log), "s6_%s", names[i]);
        if (!p[i].Start(exe, args[i], log)) {
            Check(false, "pokretanje programa");
            return;
        }
        Sleep(1000);
    }

    LogColor(LOG_CYAN, "Zagrevanje 60 s...\n");
    Sleep(WARMUP_MS);
    if (useUmdh) {
        for (int i = 0; i < 3; ++i) Snapshot(umdh, "pre", names[i], p[i].Pid());
    }

    // typeperf radi u isto vreme (pokrece se iz foldera repoa)
    char command[1024];
    snprintf(command, sizeof(command), "cmd.exe /c tools\\measure.cmd faza8_%s %u", useUmdh ? "umdh" : "rad", minutes * 60);
    HANDLE measure = RunCommand(command);
    Check(measure != NULL, "tools\\measure.cmd pokrenut");
    Sleep(minutes * 60000);
    if (measure != NULL) Check(WaitCommand(measure, 60000), "typeperf zavrsio");

    if (useUmdh) {
        for (int i = 0; i < 3; ++i) Snapshot(umdh, "posle", names[i], p[i].Pid());
        for (int i = 0; i < 3; ++i) {
            // isto kao rucno: umdh pre.txt posle.txt > razlika.txt
            snprintf(command, sizeof(command),
                "cmd.exe /s /c \"\"%s\" docs\\merenja\\umdh_pre_%s.txt docs\\merenja\\umdh_posle_%s.txt > docs\\merenja\\razlika_%s.txt\"",
                umdh, names[i], names[i], names[i]);
            Check(RunAndWait(command), "UMDH razlika napravljena");
        }
    }

    StopAndCheck(p[1], "master", 3000);
    StopAndCheck(p[2], "operater", 3000);
    StopAndCheck(p[0], "simulator", 3000);
}

// ------------------------------------------------------------------------

static bool ReadCount(const char* s, uint32_t* v) {
    char* end = NULL;
    unsigned long n = strtoul(s, &end, 10);
    if (*s == 0 || *end != 0 || n < 1 || n > 1000) return false;
    *v = (uint32_t)n;
    return true;
}

static int Usage() {
    printf("Upotreba: FunctionalTests [--shutdown | --start-stop [N] | --soak [minuta] [--umdh]]\n");
    return 2;
}

int RunShutdownMode(int argc, char** argv) {
    if (!GetModuleFileNameA(NULL, g_binDir, MAX_PATH)) return 2;
    char* slash = strrchr(g_binDir, '\\');
    if (slash == NULL) return 2;
    slash[1] = 0;
    CreateDirectoryA(LOG_DIR, NULL);
    // Ctrl+Break radi samo ako postoji konzola (npr. kad test pokrene neki alat bez nje)
    if (GetConsoleCP() == 0) AllocConsole();

    if (strcmp(argv[1], "--shutdown") == 0 && argc == 2) {
        Scenario1();
        Scenario2();
        Scenario3();
        Scenario4();
    }
    else if (strcmp(argv[1], "--start-stop") == 0 && argc <= 3) {
        uint32_t times = 20;
        if (argc == 3 && !ReadCount(argv[2], &times)) return Usage();
        StartStop(times);
    }
    else if (strcmp(argv[1], "--soak") == 0 && argc <= 4) {
        uint32_t minutes = 10;
        bool useUmdh = false;
        for (int i = 2; i < argc; ++i) {
            if (strcmp(argv[i], "--umdh") == 0) useUmdh = true;
            else if (!ReadCount(argv[i], &minutes)) return Usage();
        }
        Soak(minutes, useUmdh);
    }
    else {
        return Usage();
    }

    LogColor(g_fails == 0 ? LOG_GREEN : LOG_RED, "\nPalih provera: %d\n", g_fails);
    return g_fails == 0 ? 0 : 1;
}