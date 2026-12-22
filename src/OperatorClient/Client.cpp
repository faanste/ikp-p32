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
    Log("FINAL rtu=%u promena=%llu\n", table->Count(), (unsigned long long)totalChanges);
}
// ------------------------------------------------------------------------
// Veza
// ------------------------------------------------------------------------
bool Client::ConnectToMaster() {
    if (conn.Connect(opt.host, (uint16_t)opt.port, CONNECT_TIMEOUT_MS) != NET_OK) {
        Log("Master %s:%u nije dostupan, novi pokusaj za %u ms\n", opt.host, opt.port, RETRY_MS);
        return false;
    }
    conn.SetNoDelay();
    MsgHeader h;
    h.type = MSG_OP_HELLO;
    h.flags = 0;
    h.rtuId = 0;
    h.msgSeq = 0;
    h.length = 0;
    if (SendMsg(conn, h, NULL, 0) != NET_OK) {
        conn.Close();
        return false;
    }
    ClearTable();   // master prvo salje ceo snimak, staro stanje vise ne vazi
    lastPrintMs = NowMonoMs();
    Log("Povezan na %s:%u%s\n", opt.host, opt.port, opt.noRead ? " (--no-read, ne citam)" : "");
    return true;
}
void Client::Disconnect(const char* reason) {
    conn.Close();
    Log("Veza sa masterom prekinuta (%s), novi pokusaj za %u ms\n", reason, RETRY_MS);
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
    Log("RTU %u %s\n", h.rtuId, online ? "ONLINE" : "OFFLINE");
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
    Log("SUMMARY online=%u/%u promena/s=%llu ukupno=%llu\n", online, table->Count(),
        (unsigned long long)perSec, (unsigned long long)totalChanges);
    printedChanges = totalChanges;
    lastPrintMs = now;
}
void Client::PrintRtu(uint32_t id, RtuView* v) {
    Log("RTU %u %s\n", id, v->online ? "ONLINE" : "OFFLINE");
    char line[256];
    int pos = 0;
    uint32_t analog = 0;    // redni broj analogne, odnosno digitalne tacke
    uint32_t digital = 0;
    for (uint32_t i = 0; i < v->pointCount; ++i) {
        const PointRecord& p = v->points[i];
        int n;
        if (p.type == 0) {
            n = snprintf(line + pos, sizeof(line) - pos, "  A%u=%.2f %c",
                analog, p.value, QualityLetter(p.quality));
            analog++;
        }
        else {
            n = snprintf(line + pos, sizeof(line) - pos, "  D%u=%d %c",
                digital, p.value != 0.0f ? 1 : 0, QualityLetter(p.quality));
            digital++;
        }
        if (n > 0) pos += n;
        if (pos >= (int)sizeof(line)) pos = (int)sizeof(line) - 1;
        if ((i + 1) % 5 == 0 || i + 1 == v->pointCount) {
            Log("%s\n", line);
            pos = 0;
            line[0] = 0;
        }
    }
}
