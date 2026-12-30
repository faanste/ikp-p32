#include "TestFramework.h"
#include "ShutdownTests.h"
#include "Net/WsaInit.h"
#include "Net/TcpConnection.h"
#include "Protocol/MsgIO.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

static char g_simPath[MAX_PATH];
static uint32_t g_msgSeq = 1;
static uint8_t g_payload[MAX_PAYLOAD];
static EventRecord g_events[3276];
static PointRecord g_points[4000];

// Vlasnik procesa simulatora, test veze i privremenog izlaznog fajla.
class Harness {
public:
    // Inicijalizuje vlasnika procesa i test veze.
    Harness() {
        process = NULL;
        thread = NULL;
        logFile = INVALID_HANDLE_VALUE;
        port = 0;
        logPath[0] = 0;
        memset(&startup, 0, sizeof(startup));
        memset(&info, 0, sizeof(info));
    }

    // Gasi proces, zatvara handle-ove i brise privremeni izlazni fajl.
    ~Harness() {
        Stop();
        if (logFile != INVALID_HANDLE_VALUE) CloseHandle(logFile);
        if (logPath[0]) DeleteFileA(logPath);
    }

    // Pokrece simulator sa portom i parametrima testa.
    bool Start(uint16_t p, const char* args) {
        port = p;
        char temp[MAX_PATH];
        if (!GetTempPathA(MAX_PATH, temp)) return false;
        if (!GetTempFileNameA(temp, "p32", 0, logPath)) return false;
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = NULL;
        sa.bInheritHandle = TRUE;
        logFile = CreateFileA(
            logPath, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (logFile == INVALID_HANDLE_VALUE) return false;
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = logFile;
        startup.hStdError = logFile;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        char command[2048];
        sprintf_s(command, "\"%s\" --base-port %u %s", g_simPath, p, args);
        if (!CreateProcessA(
                g_simPath, command, NULL, NULL, TRUE, CREATE_NEW_PROCESS_GROUP, NULL, NULL, &startup, &info))
            return false;
        process = info.hProcess;
        thread = info.hThread;
        return ConnectRetry();
    }

    // Salje zahtev protokola na RTU.
    bool Request(uint8_t type, uint8_t* response, MsgHeader* h) {
        MsgHeader q = MakeHeader(type, 0, 1, g_msgSeq++);
        if (SendMsg(conn, q, NULL, 0) != NET_OK) return false;
        if (type == MSG_ACK) return true;
        return RecvMsg(conn, h, response, MAX_PAYLOAD, 1500) == NET_OK;
    }

    // Salje ACK poslednjeg dogadjaja.
    bool Ack(uint32_t seq) {
        uint8_t ackBuf[4];
        uint32_t n = EncodeAck(seq, ackBuf, sizeof(ackBuf));
        MsgHeader h = MakeHeader(MSG_ACK, 0, 1, g_msgSeq++);
        return SendMsg(conn, h, ackBuf, n) == NET_OK;
    }

    // Zatvara tekucu vezu radi testa ponovnog povezivanja.
    void DropConnection() { conn.Close(); }

    // Povezuje se ponovo na isti RTU.
    bool Reconnect() {
        conn.Close();
        return ConnectRetry();
    }

    // Gasi simulator preko Ctrl+Break i proverava kod izlaza.
    bool Stop() {
        conn.Close();
        if (!process) return true;
        GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, info.dwProcessId);
        DWORD wait = WaitForSingleObject(process, 900);
        DWORD code = 999;
        if (wait == WAIT_OBJECT_0) GetExitCodeProcess(process, &code);
        CloseHandle(process);
        CloseHandle(thread);
        process = NULL;
        thread = NULL;
        return wait == WAIT_OBJECT_0 && code == 0;
    }

    // Proverava da izlaz procesa ne sadrzi gresku invarijante.
    bool NoInvariantFailure() {
        if (logFile != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(logFile);
            CloseHandle(logFile);
            logFile = INVALID_HANDLE_VALUE;
        }
        HANDLE f = CreateFileA(logPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return false;
        char b[4096];
        DWORD n = 0;
        bool ok = true;
        while (ReadFile(f, b, sizeof(b), &n, NULL) && n) {
            for (DWORD i = 0; i + 14 <= n; ++i)
                if (memcmp(b + i, "INVARIANT FAIL", 14) == 0) ok = false;
        }
        CloseHandle(f);
        return ok;
    }

    TcpConnection conn;

private:
    // Ceka do dva sekunda da RTU pocne da slusa.
    bool ConnectRetry() {
        for (uint32_t i = 0; i < 40; ++i) {
            if (conn.Connect("127.0.0.1", port, 100) == NET_OK) {
                conn.SetNoDelay();
                return true;
            }
            Sleep(50);
        }
        return false;
    }

    HANDLE process;
    HANDLE thread;
    HANDLE logFile;
    uint16_t port;
    char logPath[MAX_PATH];
    STARTUPINFOA startup;
    PROCESS_INFORMATION info;
};

static bool EventResponse(
    Harness& h, uint16_t port, const char* opts, uint16_t* count, uint32_t* lost, uint8_t* flags) {
    if (!h.Start(port, opts)) return false;
    MsgHeader r;
    for (uint32_t i = 0; i < 50; ++i) {
        if (!h.Request(MSG_EVENT_REQ, g_payload, &r)) return false;
        if (!DecodeEventResp(g_payload, r.length, lost, g_events, 3276, count)) return false;
        if (*count) {
            *flags = r.flags;
            return true;
        }
        Sleep(30);
    }
    return false;
}

TEST(Rtu_EventsHaveIncreasingSequence) {
    Harness h;
    uint16_t n = 0;
    uint32_t lost = 0;
    ASSERT_TRUE(h.Start(22101, "--rate 50"));
    Sleep(200);
    MsgHeader r;
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
    ASSERT_TRUE(n > 1);
    for (uint16_t i = 1; i < n; ++i)
        ASSERT_EQ(g_events[i].seq, g_events[i - 1].seq + 1);
    ASSERT_TRUE(h.Ack(g_events[n - 1].seq));
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_RepeatsUntilAck) {
    Harness h;
    uint16_t n = 0, n2 = 0;
    uint32_t lost = 0, lost2 = 0, seqs[3276];
    uint8_t f = 0;
    ASSERT_TRUE(EventResponse(h, 22102, "--rate 50", &n, &lost, &f));
    for (uint16_t i = 0; i < n; ++i)
        seqs[i] = g_events[i].seq;
    MsgHeader r;
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost2, g_events, 3276, &n2));
    ASSERT_EQ(n, n2);
    for (uint16_t i = 0; i < n; ++i)
        ASSERT_EQ(g_events[i].seq, seqs[i]);
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_AckAdvancesSequence) {
    Harness h;
    uint16_t n = 0;
    uint32_t lost = 0;
    uint8_t f = 0;
    ASSERT_TRUE(EventResponse(h, 22103, "--rate 50", &n, &lost, &f));
    uint32_t last = g_events[n - 1].seq;
    ASSERT_TRUE(h.Ack(last));
    Sleep(50);
    MsgHeader r;
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
    ASSERT_TRUE(n > 0);
    ASSERT_EQ(g_events[0].seq, last + 1);
    ASSERT_TRUE(h.Ack(g_events[n - 1].seq));
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_OverflowReportsLost) {
    Harness h;
    ASSERT_TRUE(h.Start(22104, "--rate 2000 --buffer 64"));
    Sleep(1000);
    MsgHeader r;
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    uint16_t n = 0;
    uint32_t lost = 0;
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
    ASSERT_TRUE((r.flags & FLAG_OVF) != 0);
    ASSERT_TRUE(lost > 0);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(g_events[0].seq > 1);
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_IntegrityResetsEventStream) {
    Harness h;
    ASSERT_TRUE(h.Start(22105, "--rate 100 --buffer 4"));
    Sleep(1000);
    MsgHeader r;
    uint16_t n = 0;
    uint32_t lost = 0;
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
    ASSERT_TRUE((r.flags & FLAG_OVF) != 0);
    ASSERT_TRUE(lost > 0);
    ASSERT_TRUE(h.Request(MSG_INTEGRITY_REQ, g_payload, &r));
    uint32_t snap = 0;
    ASSERT_TRUE(DecodeIntegrityResp(g_payload, r.length, &snap, g_points, 4000, &n));
    ASSERT_TRUE(snap > 0);
    Sleep(20);
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
    ASSERT_TRUE(n > 0);
    ASSERT_EQ(g_events[0].seq, snap + 1);
    ASSERT_EQ(r.flags & FLAG_OVF, 0);
    ASSERT_TRUE(h.Ack(g_events[n - 1].seq));
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_MoreFlagAndDrain) {
    Harness h;
    ASSERT_TRUE(h.Start(22106, "--rate 2000 --buffer 1024 --max-events 100"));
    Sleep(1000);
    bool sawMore = false;
    MsgHeader r;
    uint16_t n = 0;
    uint32_t lost = 0;
    for (uint32_t i = 0; i < 15; ++i) {
        ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
        ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
        if (r.flags & FLAG_MORE) sawMore = true;
        if (n) ASSERT_TRUE(h.Ack(g_events[n - 1].seq));
        Sleep(5);
    }
    ASSERT_TRUE(sawMore);
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_ReconnectKeepsSequence) {
    Harness h;
    uint16_t n = 0;
    uint32_t lost = 0;
    uint8_t f = 0;
    ASSERT_TRUE(EventResponse(h, 22107, "--rate 50", &n, &lost, &f));
    uint32_t last = g_events[n - 1].seq;
    ASSERT_TRUE(h.Ack(last));
    h.DropConnection();
    ASSERT_TRUE(h.Reconnect());
    Sleep(40);
    MsgHeader r;
    ASSERT_TRUE(h.Request(MSG_EVENT_REQ, g_payload, &r));
    ASSERT_TRUE(DecodeEventResp(g_payload, r.length, &lost, g_events, 3276, &n));
    ASSERT_TRUE(n > 0);
    ASSERT_EQ(g_events[0].seq, last + 1);
    ASSERT_TRUE(h.Ack(g_events[n - 1].seq));
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(h.NoInvariantFailure());
}

TEST(Rtu_ShutdownIsFastAndClean) {
    Harness h;
    ASSERT_TRUE(h.Start(22108, "--rate 100"));
    uint64_t start = GetTickCount64();
    ASSERT_TRUE(h.Stop());
    ASSERT_TRUE(GetTickCount64() - start < 1000);
    ASSERT_TRUE(h.NoInvariantFailure());
}

int main(int argc, char** argv) {
    // --shutdown, --start-stop i --soak su testovi gasenja iz Faze 8 (ShutdownTests.cpp)
    if (argc > 1) return RunShutdownMode(argc, argv);

    WsaInit wsa;
    if (!wsa.Ok()) return 2;
    char module[MAX_PATH];
    if (!GetModuleFileNameA(NULL, module, MAX_PATH)) return 2;
    char* slash = strrchr(module, '\\');
    if (!slash) return 2;
    slash[1] = '\0';
    sprintf_s(g_simPath, "%sRtuSimulator.exe", module);
    if (GetFileAttributesA(g_simPath) == INVALID_FILE_ATTRIBUTES) {
        printf("RtuSimulator.exe nije u izlaznom folderu: %s\n", g_simPath);
        return 2;
    }
    RUN_TEST(Rtu_EventsHaveIncreasingSequence);
    RUN_TEST(Rtu_RepeatsUntilAck);
    RUN_TEST(Rtu_AckAdvancesSequence);
    RUN_TEST(Rtu_OverflowReportsLost);
    RUN_TEST(Rtu_IntegrityResetsEventStream);
    RUN_TEST(Rtu_MoreFlagAndDrain);
    RUN_TEST(Rtu_ReconnectKeepsSequence);
    RUN_TEST(Rtu_ShutdownIsFastAndClean);
    LogColor(tf::FailedTests() == 0 ? LOG_GREEN : LOG_RED, "Palih testova: %d\n", tf::FailedTests());
    return tf::FailedTests();
}
