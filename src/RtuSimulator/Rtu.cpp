#include "Rtu.h"
#include "Common/Time.h"
#include "Common/Log.h"
#include "Protocol/MsgIO.h"

static const uint32_t GENERATOR_MS = 10;         // takt generatora
static const uint32_t WAIT_MS = 500;             // cekanje izmedju provera shutdown-a
static const uint32_t SEND_TIMEOUT_MS = 2000;    // ni send ne sme da ceka beskonacno
static const uint32_t BURST_PERIOD_MS = 20000;   // --burst: na svakih 20 s
static const uint32_t BURST_LENGTH_MS = 2000;    // traje 2 s

// ------------------------------------------------------------------------
// Pravljenje i gasenje
// ------------------------------------------------------------------------

Rtu::Rtu(uint16_t rtuId, uint16_t rtuPort, const SimulatorOptions& options, Event& shutdownEvent)
    : opt(options), shutdown(shutdownEvent), ring(options.bufferSize), inflight(options.maxEvents) {
    id = rtuId;
    port = rtuPort;
    pointCount = opt.analogCount + opt.digitalCount;

    points = new PointRecord[pointCount];
    for (uint32_t i = 0; i < pointCount; ++i) {
        points[i].pointId = (uint16_t)i;
        points[i].type = i < opt.analogCount ? 0 : 1;   // prvo analogne, pa digitalne
        points[i].quality = 0;
        points[i].value = 0.0f;
        points[i].timeMs = NowUnixMs();
    }

    nextSeq = 1;
    randomState = (uint32_t)id * 2654435761u + GetTickCount();   // svaki RTU ima svoj niz brojeva
    overflow = false;
    connected = false;
    generated = 0;
    lost = 0;
    overflows = 0;
    acked = 0;
    superseded = 0;
    requests = 0;

    // sendBuf mora da primi veci od dva moguca odgovora
    pointsCopy = new PointRecord[pointCount];
    eventsCopy = new EventRecord[opt.maxEvents];
    uint32_t eventsSize = RESP_START_SIZE + opt.maxEvents * EVENT_SIZE;
    uint32_t pointsSize = RESP_START_SIZE + pointCount * POINT_SIZE;
    sendBufSize = eventsSize > pointsSize ? eventsSize : pointsSize;
    sendBuf = new uint8_t[sendBufSize];
}

Rtu::~Rtu() {
    delete[] points;
    delete[] pointsCopy;
    delete[] eventsCopy;
    delete[] sendBuf;
}

bool Rtu::Start() {
    if (listener.Listen(port) != NET_OK) {
        LogColor(LOG_RED, "RTU %u: ne mogu da slusam na portu %u\n", id, port);
        return false;
    }
    // Ako druga nit ne krene, main postavlja shutdown i ceka prvu u Join
    if (!generatorThread.Start(GeneratorEntry, this)) return false;
    return serverThread.Start(ServerEntry, this);
}

bool Rtu::Join(uint32_t timeoutMs) {
    uint64_t start = NowMonoMs();
    bool generatorDone = generatorThread.Join(timeoutMs);
    uint64_t elapsed = NowMonoMs() - start;
    uint32_t left = elapsed >= timeoutMs ? 0 : (uint32_t)(timeoutMs - elapsed);
    bool serverDone = serverThread.Join(left);
    return generatorDone && serverDone;
}

uint16_t Rtu::Id() { return id; }
uint16_t Rtu::Port() { return port; }

void Rtu::GetStats(RtuStats* s) {
    {
        ScopedLock g(lock);
        s->generated = generated;
        s->lost = lost;
        s->overflows = overflows;
        s->acked = acked;
        s->superseded = superseded;
        s->requests = requests;
        s->ringCount = ring.Count();
        s->inflightCount = inflight.Count();
        s->connected = connected;
    }
    // Svaki napravljen dogadjaj mora da bude na tacno jednom mestu
    s->invariant = s->generated == s->acked + s->lost + s->superseded + s->ringCount + s->inflightCount;
    if (!s->invariant) {
        LogColor(LOG_RED, "INVARIANT FAIL RTU %u generated=%llu acked=%llu lost=%llu superseded=%llu ring=%u inflight=%u\n",
            id, s->generated, s->acked, s->lost, s->superseded, s->ringCount, s->inflightCount);
    }
}

void Rtu::GeneratorEntry(void* arg) { ((Rtu*)arg)->GeneratorLoop(); }
void Rtu::ServerEntry(void* arg) { ((Rtu*)arg)->ServerLoop(); }

// ------------------------------------------------------------------------
// Generator promena
// ------------------------------------------------------------------------

void Rtu::GeneratorLoop() {
    if (pointCount == 0) return;   // nema sta da se menja
    uint64_t start = NowMonoMs();
    uint64_t previous = start;
    double budget = 0.0;           // koliko promena treba napraviti, sa decimalama

    while (!shutdown.Wait(GENERATOR_MS)) {
        uint64_t now = NowMonoMs();
        uint64_t elapsed = now - previous;
        previous = now;

        uint32_t rate = opt.rate;
        bool burstNow = (now - start) % BURST_PERIOD_MS < BURST_LENGTH_MS;
        if (opt.burst != 0 && burstNow) rate *= opt.burst;

        // npr. 100 u sekundi i takt 10 ms = 1 promena; ostatak se prenosi u sledeci krug
        budget += (double)rate * elapsed / 1000.0;
        uint32_t n = (uint32_t)budget;
        if (n > rate) n = rate;
        budget -= n;

        ScopedLock g(lock);
        for (uint32_t i = 0; i < n; ++i) MakeEventLocked();
    }
}

// Menja jednu nasumicnu tacku i upisuje dogadjaj u ring.
void Rtu::MakeEventLocked() {
    // xorshift, jednostavan generator nasumicnih brojeva
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;

    PointRecord& p = points[randomState % pointCount];
    if (p.type == 1) {
        p.value = p.value == 0.0f ? 1.0f : 0.0f;       // digitalna: 0 <-> 1
    }
    else {
        int step = (int)(randomState % 2001u) - 1000;  // analogna: pomeraj od -1 do 1
        p.value += (float)step / 1000.0f;
    }
    p.timeMs = NowUnixMs();

    EventRecord e;
    e.seq = nextSeq;
    e.pointId = p.pointId;
    e.type = p.type;
    e.quality = p.quality;
    e.value = p.value;
    e.timeMs = p.timeMs;
    nextSeq++;
    generated++;

    if (ring.Push(e)) {      // bafer je pun, najstariji je pregazen
        lost++;
        if (!overflow) overflows++;
        overflow = true;
    }
}

// ------------------------------------------------------------------------
// Server - odgovara masteru
// ------------------------------------------------------------------------

void Rtu::ServerLoop() {
    while (!shutdown.Wait(0)) {
        TcpConnection conn;
        if (listener.Accept(&conn, WAIT_MS) != NET_OK) continue;
        conn.SetNoDelay();
        conn.SetSendTimeout(SEND_TIMEOUT_MS);
        {
            ScopedLock g(lock);
            connected = true;
        }
        ServeMaster(conn);
        conn.Close();
        {
            ScopedLock g(lock);
            connected = false;
        }
    }
    listener.Close();
}

// Radi dok traje veza. Kod bilo kakve greske se vraca, pa se veza zatvara.
void Rtu::ServeMaster(TcpConnection& conn) {
    uint8_t recvBuf[4];   // samo ACK ima payload, i to 4 B
    while (!shutdown.Wait(0)) {
        NetResult r = conn.WaitReadable(WAIT_MS);
        if (r == NET_TIMEOUT) continue;
        if (r != NET_OK) return;

        MsgHeader h;
        if (RecvMsg(conn, &h, recvBuf, sizeof(recvBuf), WAIT_MS) != NET_OK) return;
        if (h.rtuId != id) return;

        bool ok = false;
        if (h.type == MSG_ACK) {
            ok = HandleAck(recvBuf, h.length);
        }
        else if (h.type == MSG_EVENT_REQ || h.type == MSG_INTEGRITY_REQ) {
            if (ShouldStall()) {
                shutdown.Wait(opt.stallMs);   // namerno cuti, pa zatvara vezu
                return;
            }
            if (h.type == MSG_EVENT_REQ) ok = HandleEventReq(conn, h.msgSeq);
            else ok = HandleIntegrityReq(conn, h.msgSeq);
        }
        if (!ok) return;
    }
}

// Broji zahteve. Vraca true samo jednom, za zahtev broj stallAfter.
bool Rtu::ShouldStall() {
    ScopedLock g(lock);
    requests++;
    return opt.stallAfter != 0 && requests == opt.stallAfter;
}

// Salje najstarije dogadjaje. Ostaju u inflight dok ne stigne ACK.
bool Rtu::HandleEventReq(TcpConnection& conn, uint32_t msgSeq) {
    uint16_t count;
    uint32_t lostNow;
    uint8_t flags = 0;
    {
        ScopedLock g(lock);
        // Ako prethodni jos nisu potvrdjeni, salju se ponovo isti
        if (inflight.IsEmpty()) ring.MoveTo(inflight, opt.maxEvents);
        count = (uint16_t)inflight.CopyTo(eventsCopy, opt.maxEvents);
        lostNow = (uint32_t)lost;
        if (overflow) flags |= FLAG_OVF;
        if (!ring.IsEmpty()) flags |= FLAG_MORE;
    }
    uint32_t len = EncodeEventResp(lostNow, eventsCopy, count, sendBuf, sendBufSize);
    if (len == 0) return false;
    MsgHeader h = MakeHeader(MSG_EVENT_RESP, flags, id, msgSeq);
    return SendMsg(conn, h, sendBuf, len) == NET_OK;
}

// Salje sve vrednosti. Stari dogadjaji vise nisu potrebni, pa se brisu.
bool Rtu::HandleIntegrityReq(TcpConnection& conn, uint32_t msgSeq) {
    uint32_t snapSeq;
    {
        ScopedLock g(lock);
        for (uint32_t i = 0; i < pointCount; ++i) pointsCopy[i] = points[i];
        snapSeq = nextSeq - 1;
        superseded += ring.Clear();
        superseded += inflight.Clear();
        overflow = false;
    }
    uint32_t len = EncodeIntegrityResp(snapSeq, pointsCopy, (uint16_t)pointCount, sendBuf, sendBufSize);
    if (len == 0) return false;
    MsgHeader h = MakeHeader(MSG_INTEGRITY_RESP, 0, id, msgSeq);
    return SendMsg(conn, h, sendBuf, len) == NET_OK;
}

// Brise potvrdjene dogadjaje.
bool Rtu::HandleAck(const uint8_t* payload, uint32_t len) {
    uint32_t seq = 0;
    if (!DecodeAck(payload, len, &seq)) return false;
    ScopedLock g(lock);
    acked += inflight.AckUpTo(seq);
    return true;
}
