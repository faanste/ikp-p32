#include "Client.h"
#include "Common/Log.h"
#include "Common/Time.h"
#include "Protocol/MsgIO.h"
#include <stdio.h>

// Konstante iz plana 7.4
static const uint32_t CONNECT_TIMEOUT_MS = 1000;
static const uint32_t RETRY_MS = 2000;      // pauza izmedju pokusaja povezivanja
static const uint32_t WAIT_MS = 500;        // cekanje podataka izmedju provera shutdown-a
static const uint32_t RECV_TIMEOUT_MS = 2000;
static const uint32_t PRINT_MS = 2000;

static char QualityLetter(uint8_t q) {
    if (q == 0) return 'G';   // GOOD
    if (q == 1) return 'I';   // INVALID
    return 'C';               // COMM_LOST
}

Client::Client(const ClientOptions& options, Event& shutdownEvent)
    : opt(options), shutdown(shutdownEvent) {
    table = new HashMap<RtuView>();
    recvBuf = new uint8_t[MAX_PAYLOAD];
    changes = new ChangeRecord[MAX_CHANGES];
    lastPrintMs = 0;
    totalChanges = 0;
    printedChanges = 0;
}

Client::~Client() {
    conn.Close();
    ClearTable();
    delete table;
    delete[] recvBuf;
    delete[] changes;
}

void Client::Run() {
    while (!shutdown.Wait(0)) {
        if (!conn.IsOpen()) {
            if (!ConnectToMaster()) shutdown.Wait(RETRY_MS);
            continue;
        }
        if (opt.noRead) {
            shutdown.Wait(WAIT_MS);   // namerno ne cita, master treba da ga izbaci
            continue;
        }
        NetResult r = conn.WaitReadable(WAIT_MS);
        if (r == NET_OK) ReceiveOne();
        else if (r != NET_TIMEOUT) Disconnect("greska soketa");
        PrintIfDue();
    }
    LogColor(LOG_CYAN, "FINAL rtu=%u promena=%llu\n", table->Count(), totalChanges);
}

// ------------------------------------------------------------------------
// Veza
// ------------------------------------------------------------------------

bool Client::ConnectToMaster() {
    if (conn.Connect(opt.host, (uint16_t)opt.port, CONNECT_TIMEOUT_MS) != NET_OK) {
        LogColor(LOG_YELLOW,
            "Master %s:%u nije dostupan, novi pokusaj za %u ms\n", opt.host, opt.port, RETRY_MS);
        return false;
    }
    conn.SetNoDelay();

    MsgHeader h = MakeHeader(MSG_OP_HELLO, 0, 0, 0);
    if (SendMsg(conn, h, NULL, 0) != NET_OK) {
        conn.Close();
        return false;
    }
    ClearTable();   // master prvo salje ceo snimak, staro stanje vise ne vazi
    lastPrintMs = NowMonoMs();
    LogColor(LOG_GREEN,
        "Povezan na %s:%u%s\n", opt.host, opt.port, opt.noRead ? " (--no-read, ne citam)" : "");
    return true;
}

void Client::Disconnect(const char* reason) {
    conn.Close();
    LogColor(LOG_RED, "Veza sa masterom prekinuta (%s), novi pokusaj za %u ms\n", reason, RETRY_MS);
    shutdown.Wait(RETRY_MS);
}

// ------------------------------------------------------------------------
// Prijem poruka
// ------------------------------------------------------------------------

void Client::ReceiveOne() {
    MsgHeader h;
    NetResult r = RecvMsg(conn, &h, recvBuf, MAX_PAYLOAD, RECV_TIMEOUT_MS);
    if (r != NET_OK) {
        if (r == NET_CLOSED) Disconnect("master zatvorio vezu");
        else if (r == NET_TIMEOUT) Disconnect("poruka nije stigla cela");
        else if (r == NET_BAD_MSG) Disconnect("neispravno zaglavlje");
        else Disconnect("greska soketa");
        return;
    }

    bool ok = false;
    if (h.type == MSG_OP_SNAPSHOT) ok = HandleSnapshot(h);
    else if (h.type == MSG_OP_CHANGES) ok = HandleChanges(h);
    else if (h.type == MSG_OP_RTU_STATUS) ok = HandleStatus(h);
    if (!ok) Disconnect("neispravna poruka");
}

bool Client::HandleSnapshot(const MsgHeader& h) {
    // broj tacaka sledi iz duzine poruke, a Decode proverava da se slaze sa count
    if (h.length < SNAP_START_SIZE) return false;
    uint16_t maxCount = (uint16_t)((h.length - SNAP_START_SIZE) / POINT_SIZE);

    RtuView* v = new RtuView;
    v->points = new PointRecord[maxCount];
    v->pointCount = 0;
    bool ok = DecodeOpSnapshot(recvBuf, h.length, &v->online, v->points, maxCount, &v->pointCount);
    for (uint16_t i = 0; ok && i < v->pointCount; ++i) {
        if (v->points[i].pointId != i) ok = false;   // tacke moraju ici redom
    }
    if (!ok) {
        DeleteView(h.rtuId, v, NULL);
        return false;
    }

    RtuView* old = table->Remove(h.rtuId);
    if (old != NULL) DeleteView(h.rtuId, old, NULL);
    table->Insert(h.rtuId, v);
    return true;
}

bool Client::HandleChanges(const MsgHeader& h) {
    uint16_t count = 0;
    if (!DecodeOpChanges(recvBuf, h.length, changes, MAX_CHANGES, &count)) return false;
    for (uint16_t i = 0; i < count; ++i) {
        RtuView* v = table->Find(changes[i].rtuId);
        if (v == NULL || changes[i].point.pointId >= v->pointCount) return false;
        v->points[changes[i].point.pointId] = changes[i].point;
    }
    totalChanges += count;
    return true;
}

bool Client::HandleStatus(const MsgHeader& h) {
    bool online = false;
    if (!DecodeOpRtuStatus(recvBuf, h.length, &online)) return false;
    RtuView* v = table->Find(h.rtuId);
    if (v == NULL) return false;
    v->online = online;
    LogColor(online ? LOG_GREEN : LOG_RED, "RTU %u %s\n", h.rtuId, online ? "ONLINE" : "OFFLINE");
    return true;
}

// ------------------------------------------------------------------------
// Tabela
// ------------------------------------------------------------------------

void Client::DeleteView(uint32_t, RtuView* v, void*) {
    delete[] v->points;
    delete v;
}

void Client::ClearTable() {
    table->ForEach(DeleteView, NULL);   // mapa ne brise objekte, samo pokazivace
    delete table;
    table = new HashMap<RtuView>();
}

// ------------------------------------------------------------------------
// Ispis na 2 s, isti format tacaka kao TI na masteru
// ------------------------------------------------------------------------

void Client::CountOnline(uint32_t, RtuView* v, void* ctx) {
    if (v->online) (*(uint32_t*)ctx)++;
}

void Client::PrintView(uint32_t id, RtuView* v, void* ctx) {
    ((Client*)ctx)->PrintRtu(id, v);
}

void Client::PrintIfDue() {
    uint64_t now = NowMonoMs();
    if (now - lastPrintMs < PRINT_MS || !conn.IsOpen()) return;

    if (!opt.summary) table->ForEach(PrintView, this);

    uint32_t online = 0;
    table->ForEach(CountOnline, &online);
    uint64_t perSec = (totalChanges - printedChanges) * 1000 / (now - lastPrintMs);
    LogColor(online == table->Count() ? LOG_GREEN : LOG_YELLOW,
        "SUMMARY online=%u/%u promena/s=%llu ukupno=%llu\n", online, table->Count(),
        perSec, totalChanges);
    printedChanges = totalChanges;
    lastPrintMs = now;
}

void Client::PrintRtu(uint32_t id, RtuView* v) {
    LogColor(v->online ? LOG_GREEN : LOG_RED, "RTU %u %s\n", id, v->online ? "ONLINE" : "OFFLINE");
    char line[512];
    int pos = 0;
    uint32_t analog = 0;    // redni broj analogne, odnosno digitalne tacke
    uint32_t digital = 0;
    WORD color = LOG_WHITE;
    for (uint32_t i = 0; i < v->pointCount; ++i) {
        const PointRecord& p = v->points[i];
        char text[64];
        if (p.type == 0) {
            snprintf(text, sizeof(text), "A%u=%.2f %c",
                analog, p.value, QualityLetter(p.quality));
            analog++;
        }
        else {
            snprintf(text, sizeof(text), "D%u=%d %c",
                digital, p.value != 0.0f ? 1 : 0, QualityLetter(p.quality));
            digital++;
        }
        // analogne belo, digitalne tirkizno, sivo ako vrednost nije GOOD
        if (p.quality != 0) color = LOG_GRAY;
        else if (p.type != 0 && color == LOG_WHITE) color = LOG_CYAN;
        pos += snprintf(line + pos, sizeof(line) - pos, "  %-14s", text);   // kolone poravnate kao na masteru
        if ((i + 1) % 5 == 0 || i + 1 == v->pointCount) {
            LogColor(color, "%s\n", line);
            color = LOG_WHITE;
            pos = 0;
            line[0] = 0;
        }
    }
}
