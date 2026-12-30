#include "Master.h"
#include "Common/Log.h"
#include "Common/Time.h"
#include "Protocol/MsgIO.h"
#include <stdio.h>
#include <string.h>

// Konstante iz plana (6.3, 6.4, 6.5, P9)
static const uint32_t TIMER_TICK_MS = 100;        // takt TR-a
static const uint32_t PRINT_MS = 2000;            // TI ispis
static const uint32_t POP_TIMEOUT_MS = 500;       // TW ceka posao najvise ovoliko
static const uint32_t CONNECT_TIMEOUT_MS = 800;   // Connect u RECONNECT poslu; < 1 s zbog gasenja (8.3, test 2)
static const uint32_t MIN_BACKOFF_MS = 1000;
static const uint32_t MAX_BACKOFF_MS = 10000;
static const uint32_t MAX_ROUNDS = 10;            // najvise krugova MORE po jednom poslu
static const uint32_t STOP_TIMEOUT_MS = 5000;     // ukupno za Join svih niti
static const uint16_t MAX_EVENTS_PER_RESP = 3276; // (MAX_PAYLOAD - 6) / 20
static const uint16_t MAX_POINTS = 4095;          // (MAX_PAYLOAD - 6) / 16

static const char* TypeName(uint8_t type) {
    switch (type) {
    case MSG_EVENT_REQ: return "EVENT_REQ";
    case MSG_INTEGRITY_REQ: return "INTEGRITY_REQ";
    case MSG_ACK: return "ACK";
    case MSG_EVENT_RESP: return "EVENT_RESP";
    case MSG_INTEGRITY_RESP: return "INTEGRITY_RESP";
    default: return "?";
    }
}

static char QualityLetter(uint8_t q) {
    if (q == QUALITY_GOOD) return 'G';
    if (q == QUALITY_INVALID) return 'I';
    return 'C';
}

// Koliko je ostalo od ukupnog roka totalMs koji je poceo u startMs
static uint32_t Remaining(uint64_t startMs, uint32_t totalMs) {
    uint64_t elapsed = NowMonoMs() - startMs;
    return elapsed >= totalMs ? 0 : (uint32_t)(totalMs - elapsed);
}

// ------------------------------------------------------------------------
// Pravljenje i gasenje
// ------------------------------------------------------------------------

Master::Master(const MasterOptions& options, Event& shutdownEvent)
    : opt(options), shutdown(shutdownEvent), queue(options.rtuCount) {
    all = new RtuState * [opt.rtuCount];
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        uint16_t id = (uint16_t)(opt.firstId + i);
        uint16_t port = (uint16_t)(opt.rtuBasePort + i);
        all[i] = new RtuState(id, port, opt.analogCount, opt.digitalCount);
        map.Insert(id, all[i]);
    }
    workers = NULL;
    workersStarted = 0;
    printPoints = new MasterPoint[opt.analogCount + opt.digitalCount];
    startMs = 0;
    lastReceivedTotal = 0;
    threadsHung = false;
    operatorServer = new OperatorServer(opt, all, shutdown);
}

Master::~Master() {
    if (threadsHung) {
        // Neka nit jos radi i koristi ove objekte; bolje curenje nego pad.
        LogColor(LOG_RED, "Master: neke niti nisu zavrsile, objekti se ne brisu.\n");
        return;
    }
    delete operatorServer;   // pre RTU objekata, jer ih koristi
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        map.Remove(all[i]->id);
        delete all[i];
    }
    delete[] all;
    if (workers != NULL) {
        for (uint32_t i = 0; i < opt.workers; ++i) {
            delete[] workers[i].recvBuf;
            delete[] workers[i].events;
            delete[] workers[i].points;
        }
        delete[] workers;
    }
    delete[] printPoints;
}

bool Master::Start() {
    startMs = NowMonoMs();

    // Rasporedjeni rokovi (6.3): RTU i se prvi put povezuje u start + i * 1000 / K,
    // pa se svi ne jave u istom taktu.
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        ScopedLock g(all[i]->cs);
        all[i]->reconnectAtMs = startMs + (uint64_t)i * 1000u / opt.rtuCount;
    }

    workers = new Worker[opt.workers];
    for (uint32_t i = 0; i < opt.workers; ++i) {
        workers[i].master = this;
        workers[i].index = i;
        workers[i].recvBuf = new uint8_t[MAX_PAYLOAD];
        workers[i].events = new EventRecord[MAX_EVENTS_PER_RESP];
        workers[i].points = new PointRecord[MAX_POINTS];
    }

    for (uint32_t i = 0; i < opt.workers; ++i) {
        if (!workers[i].thread.Start(WorkerEntry, &workers[i])) {
            LogColor(LOG_RED, "Master: ne mogu da pokrenem TW %u\n", i);
            return false;
        }
        workersStarted++;
    }
    if (!timerThread.Start(TimerEntry, this)) {
        LogColor(LOG_RED, "Master: ne mogu da pokrenem TR\n");
        return false;
    }
    if (!printerThread.Start(PrinterEntry, this)) {
        LogColor(LOG_RED, "Master: ne mogu da pokrenem TI\n");
        return false;
    }
    if (!operatorServer->Start()) return false;

    LogColor(LOG_CYAN, "Master: %u RTU-ova (%s:%u..%u, ID %u..%u), %u TW, event %u ms, integrity %u ms, timeout %u ms\n",
        opt.rtuCount, opt.rtuHost, opt.rtuBasePort, opt.rtuBasePort + opt.rtuCount - 1,
        opt.firstId, opt.firstId + opt.rtuCount - 1, opt.workers,
        opt.eventMs, opt.integrityMs, opt.timeoutMs);
    return true;
}

bool Master::Stop() {
    shutdown.Set();
    uint64_t t0 = NowMonoMs();
    bool ok = true;

    // 1. TR prestaje da puni red (<= 100 ms)
    if (!timerThread.Join(Remaining(t0, STOP_TIMEOUT_MS))) {
        LogColor(LOG_RED, "Gasenje: TR nije zavrsila\n");
        ok = false;
    }
    // 2. Zatvaranje reda budi TW-ove koji cekaju u Pop
    queue.Close();
    for (uint32_t i = 0; i < workersStarted; ++i) {
        if (!workers[i].thread.Join(Remaining(t0, STOP_TIMEOUT_MS))) {
            LogColor(LOG_RED, "Gasenje: TW %u nije zavrsila\n", i);
            ok = false;
        }
    }
    // 3. TI (<= 2 s)
    if (!printerThread.Join(Remaining(t0, STOP_TIMEOUT_MS))) {
        LogColor(LOG_RED, "Gasenje: TI nije zavrsila\n");
        ok = false;
    }
    // 4. TK i TN, pa zatvaranje veza ka operaterima
    if (!operatorServer->Stop(Remaining(t0, STOP_TIMEOUT_MS))) ok = false;

    if (!ok) {
        threadsHung = true;
        return false;
    }

    // 5. Sve niti su zavrsile, pa veze sme da zatvori main
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        if (all[i]->conn.IsOpen()) {
            all[i]->conn.Close();
            Log("RTU %u: veza zatvorena (gasenje mastera)\n", all[i]->id);
        }
    }
    LogColor(LOG_GREEN, "Gasenje: sve niti zavrsene za %llu ms\n", NowMonoMs() - t0);
    return true;
}

void Master::TimerEntry(void* arg) { ((Master*)arg)->TimerLoop(); }
void Master::WorkerEntry(void* arg) { Worker* w = (Worker*)arg; w->master->WorkerLoop(w); }
void Master::PrinterEntry(void* arg) { ((Master*)arg)->PrinterLoop(); }

// ------------------------------------------------------------------------
// TR - tajmer (6.3)
// ------------------------------------------------------------------------

void Master::TimerLoop() {
    while (!shutdown.Wait(TIMER_TICK_MS)) {
        uint64_t now = NowMonoMs();
        for (uint32_t i = 0; i < opt.rtuCount; ++i) {
            ScheduleRtu(all[i], now);
        }
    }
}

void Master::ScheduleRtu(RtuState* rtu, uint64_t now) {
    bool pushFailed = false;
    {
        ScopedLock g(rtu->cs);
        if (rtu->busy) return;   // najvise 1 posao po RTU-u

        Job job;
        job.rtuId = rtu->id;
        job.kind = 0;
        if (!rtu->online) {
            if (now >= rtu->reconnectAtMs) job.kind = JOB_RECONNECT;
        }
        else if (rtu->integrityDue || now >= rtu->nextIntegrityMs) {
            job.kind = JOB_INTEGRITY;
        }
        else if (now >= rtu->nextEventMs) {
            job.kind = JOB_EVENT_POLL;
            rtu->nextEventMs += opt.eventMs;
            if (rtu->nextEventMs <= now) rtu->nextEventMs = now + opt.eventMs;  // zakasnili smo
        }
        if (job.kind == 0) return;

        // Push pod lokotom RTU-a je dozvoljen: redosled lokota je RTU -> queue_cs.
        rtu->busy = true;
        bool ok = (job.kind == JOB_EVENT_POLL) ? queue.PushBack(job) : queue.PushFront(job);
        if (!ok) {
            rtu->busy = false;
            pushFailed = true;
        }
    }
    // Log van lokota (pravilo 6.6). Ne bi smelo da se desi: kapacitet reda je K.
    if (pushFailed && !shutdown.Wait(0)) {
        LogColor(LOG_YELLOW, "UPOZORENJE: red poslova nije primio posao za RTU %u\n", rtu->id);
    }
}

// ------------------------------------------------------------------------
// TW - radne niti (6.4)
// ------------------------------------------------------------------------

void Master::WorkerLoop(Worker* w) {
    for (;;) {
        Job job;
        if (!queue.Pop(&job, POP_TIMEOUT_MS)) {
            if (shutdown.Wait(0)) break;   // red je zatvoren pri gasenju
            continue;                      // samo timeout
        }
        RtuState* rtu = map.Find(job.rtuId);   // mapa se ne menja posle starta
        if (rtu == NULL) {
            LogColor(LOG_RED, "TW %u: posao za nepoznat RTU %u\n", w->index, job.rtuId);
            continue;
        }
        if (shutdown.Wait(0)) {
            ScopedLock g(rtu->cs);
            rtu->busy = false;
            break;
        }

        if (job.kind == JOB_RECONNECT) DoReconnect(w, rtu);
        else if (job.kind == JOB_INTEGRITY) DoIntegrity(w, rtu);
        else DoEventPoll(w, rtu);

        FinishJob(rtu);
    }
}

// Kraj posla: ako treba integrity (OVF ili rupa), posao se predaje dalje kao
// PushFront(JOB_INTEGRITY) i busy ostaje true, pa TR ne moze da ubaci drugi posao.
void Master::FinishJob(RtuState* rtu) {
    ScopedLock g(rtu->cs);
    if (rtu->online && rtu->integrityDue && !shutdown.Wait(0)) {
        Job j;
        j.rtuId = rtu->id;
        j.kind = JOB_INTEGRITY;
        if (queue.PushFront(j)) return;   // busy ostaje true
    }
    rtu->busy = false;
}

void Master::DoReconnect(Worker* w, RtuState* rtu) {
    NetResult r = rtu->conn.Connect(opt.rtuHost, rtu->port, CONNECT_TIMEOUT_MS);
    uint64_t now = NowMonoMs();

    if (r != NET_OK) {
        uint32_t waitMs;
        {
            ScopedLock g(rtu->cs);
            rtu->c.connectFails++;
            waitMs = rtu->backoffMs;
            rtu->reconnectAtMs = now + rtu->backoffMs;
            rtu->backoffMs = rtu->backoffMs * 2 > MAX_BACKOFF_MS ? MAX_BACKOFF_MS : rtu->backoffMs * 2;
        }
        if (!opt.summary) {
            LogColor(LOG_YELLOW, "RTU %u: povezivanje na %s:%u nije uspelo (%s), novi pokusaj za %u ms\n",
                rtu->id, opt.rtuHost, rtu->port, r == NET_TIMEOUT ? "timeout" : "odbijeno", waitMs);
        }
        return;
    }

    rtu->conn.SetNoDelay();
    rtu->conn.SetSendTimeout(opt.timeoutMs);   // ni send ne sme da ceka beskonacno
    {
        ScopedLock g(rtu->cs);
        rtu->online = true;
        rtu->backoffMs = MIN_BACKOFF_MS;
        rtu->nextEventMs = now + opt.eventMs;
    }
    LogColor(LOG_GREEN, "RTU %u ONLINE (%s:%u)\n", rtu->id, opt.rtuHost, rtu->port);

    // P9: posle svakog povezivanja odmah integrity, u istom poslu.
    // Ovo resava i restart simulatora (seq krece od 1, a master ima stari lastSeq).
    DoIntegrity(w, rtu);
}

// Salje zahtev bez payload-a i ceka odgovor. Proverava type, rtu_id i msg_seq.
// Vraca true ako je stigao ispravan odgovor. Kod greske je RTU vec OFFLINE.
// Vraca false i kad je pocelo gasenje (tada RTU ostaje kakav jeste).
bool Master::Request(Worker* w, RtuState* rtu, uint8_t reqType, uint8_t respType, MsgHeader* resp) {
    MsgHeader h = MakeHeader(reqType, 0, rtu->id, ++rtu->msgSeq);

    NetResult r = SendMsg(rtu->conn, h, NULL, 0);
    if (r != NET_OK) {
        FailNet(rtu, r, TypeName(reqType));
        return false;
    }

    r = RecvMsg(rtu->conn, resp, w->recvBuf, MAX_PAYLOAD, opt.timeoutMs);
    if (shutdown.Wait(0)) return false;
    if (r != NET_OK) {
        FailNet(rtu, r, TypeName(respType));
        return false;
    }

    char reason[96];
    if (resp->type != respType) {
        snprintf(reason, sizeof(reason), "neocekivan type 0x%02X umesto %s", resp->type, TypeName(respType));
        GoOffline(rtu, FAIL_PROTOCOL, reason);
        return false;
    }
    if (resp->rtuId != rtu->id) {
        snprintf(reason, sizeof(reason), "pogresan rtu_id %u", resp->rtuId);
        GoOffline(rtu, FAIL_PROTOCOL, reason);
        return false;
    }
    if (resp->msgSeq != h.msgSeq) {
        snprintf(reason, sizeof(reason), "pogresan msg_seq %u umesto %u", resp->msgSeq, h.msgSeq);
        GoOffline(rtu, FAIL_PROTOCOL, reason);
        return false;
    }
    return true;
}

bool Master::SendAck(RtuState* rtu, uint32_t lastSeq) {
    uint8_t payload[4];
    uint32_t len = EncodeAck(lastSeq, payload, sizeof(payload));
    MsgHeader h = MakeHeader(MSG_ACK, 0, rtu->id, ++rtu->msgSeq);
    NetResult r = SendMsg(rtu->conn, h, payload, len);
    if (r != NET_OK) {
        FailNet(rtu, r, "ACK");
        return false;
    }
    return true;
}

// Trazi snimak svih tacaka i upisuje ga u stanje RTU-a.
bool Master::DoIntegrity(Worker* w, RtuState* rtu) {
    uint32_t snapSeq = 0;
    if (!RequestSnapshot(w, rtu, &snapSeq)) return false;

    uint32_t count = rtu->pointCount;
    uint64_t now = NowMonoMs();
    uint64_t ovfToInt = 0;
    {
        ScopedLock g(rtu->cs);
        for (uint32_t i = 0; i < count; ++i) {
            const PointRecord& p = w->points[i];
            MasterPoint& mp = rtu->points[p.pointId];
            mp.value = p.value;
            mp.type = p.type;
            mp.quality = p.quality;
            mp.timeMs = p.timeMs;
            mp.dirty = true;
        }
        // P12: RTU je ispraznio ring i inflight, sledeci dogadjaj je snapSeq + 1
        rtu->lastSeq = snapSeq;
        rtu->integrityDue = false;
        rtu->nextIntegrityMs = now + opt.integrityMs;
        rtu->c.integrityPolls++;
        if (rtu->ovfAtMs != 0) {
            ovfToInt = now - rtu->ovfAtMs;
            if (ovfToInt > rtu->c.ovfToIntMaxMs) rtu->c.ovfToIntMaxMs = ovfToInt;
            rtu->ovfAtMs = 0;
        }
    }
    if (!opt.summary) {
        if (ovfToInt != 0) {
            Log("RTU %u: integrity snap_seq=%u (%u tacaka), %llu ms posle OVF/rupe\n",
                rtu->id, snapSeq, count, ovfToInt);
        }
        else {
            Log("RTU %u: integrity snap_seq=%u (%u tacaka)\n", rtu->id, snapSeq, count);
        }
    }
    return true;
}

// Salje INTEGRITY_REQ i cita snimak u w->points. Kod greske je RTU vec OFFLINE.
bool Master::RequestSnapshot(Worker* w, RtuState* rtu, uint32_t* snapSeq) {
    MsgHeader resp;
    if (!Request(w, rtu, MSG_INTEGRITY_REQ, MSG_INTEGRITY_RESP, &resp)) return false;

    uint16_t count = 0;
    if (!DecodeIntegrityResp(w->recvBuf, resp.length, snapSeq, w->points, MAX_POINTS, &count)) {
        GoOffline(rtu, FAIL_PROTOCOL, "neispravan INTEGRITY_RESP");
        return false;
    }
    if (count != rtu->pointCount) {
        char reason[96];
        snprintf(reason, sizeof(reason), "RTU ima %u tacaka, master ocekuje %u (proveri --analog/--digital)",
            count, rtu->pointCount);
        GoOffline(rtu, FAIL_PROTOCOL, reason);
        return false;
    }
    for (uint16_t i = 0; i < count; ++i) {
        if (w->points[i].pointId >= rtu->pointCount) {
            GoOffline(rtu, FAIL_PROTOCOL, "point_id van opsega u snimku");
            return false;
        }
    }
    return true;
}

// Integrity treba uraditi cim moze. Pamti se kad je prvi put zatrazen. Poziva se pod cs.
static void AskIntegrityLocked(RtuState* rtu) {
    rtu->integrityDue = true;
    if (rtu->ovfAtMs == 0) rtu->ovfAtMs = NowMonoMs();
}

// Kasnjenje RTU -> master (isti racunar, isti sat). Poziva se pod cs.
static void AddLatencyLocked(RtuState* rtu, uint64_t eventMs, uint64_t nowMs) {
    uint64_t d = nowMs > eventMs ? nowMs - eventMs : 0;
    // od starta
    rtu->c.latSumMs += d;
    rtu->c.latCount++;
    if (d > rtu->c.latMaxMs) rtu->c.latMaxMs = d;
    // od poslednjeg ispisa
    rtu->latSumIntervalMs += d;
    rtu->latCountInterval++;
    if (d > rtu->latMaxIntervalMs) rtu->latMaxIntervalMs = d;
}

// Upisuje jedan dogadjaj u stanje RTU-a. Vraca koliko ih je izgubljeno pre njega. Poziva se pod cs.
static uint64_t SaveEventLocked(RtuState* rtu, const EventRecord& e, uint64_t nowMs) {
    if (e.seq <= rtu->lastSeq) {
        rtu->c.duplicates++;   // vec primljen (ACK nije stigao), samo ga preskacemo
        return 0;
    }
    // P7: ako seq nije sledeci po redu, nesto je izgubljeno -> integrity
    uint64_t gap = e.seq - rtu->lastSeq - 1;
    if (gap > 0) {
        rtu->c.gapLost += gap;
        AskIntegrityLocked(rtu);
    }

    MasterPoint& p = rtu->points[e.pointId];
    p.value = e.value;
    p.type = e.type;
    p.quality = e.quality;
    p.timeMs = e.timeMs;
    p.dirty = true;
    rtu->lastSeq = e.seq;
    rtu->c.received++;
    AddLatencyLocked(rtu, e.timeMs, nowMs);
    return gap;
}

// Trazi dogadjaje dok ih RTU ima (flag MORE), najvise MAX_ROUNDS puta.
bool Master::DoEventPoll(Worker* w, RtuState* rtu) {
    for (uint32_t round = 0; round < MAX_ROUNDS; ++round) {
        if (shutdown.Wait(0)) return false;

        MsgHeader resp;
        uint16_t count = 0;
        uint32_t lost = 0;
        if (!RequestEvents(w, rtu, &resp, &count, &lost)) return false;

        bool ovf = (resp.flags & FLAG_OVF) != 0;
        bool more = (resp.flags & FLAG_MORE) != 0;
        uint64_t nowMs = NowUnixMs();
        uint64_t gap = 0;
        uint32_t ackSeq;
        bool needIntegrity;
        {
            ScopedLock g(rtu->cs);
            rtu->c.eventPolls++;
            rtu->c.rtuLost = lost;
            for (uint16_t i = 0; i < count; ++i) gap += SaveEventLocked(rtu, w->events[i], nowMs);
            if (ovf) {
                rtu->c.ovfSeen++;
                AskIntegrityLocked(rtu);
            }
            ackSeq = rtu->lastSeq;
            needIntegrity = rtu->integrityDue;
        }

        if (gap != 0 && !opt.summary) {
            LogColor(LOG_YELLOW, "RTU %u: rupa u seq, izgubljeno %llu dogadjaja -> integrity\n", rtu->id, gap);
        }
        if (ovf && !opt.summary) {
            LogColor(LOG_YELLOW, "RTU %u: OVF (RTU javlja lost=%u) -> integrity\n", rtu->id, lost);
        }

        // P6: ACK samo ako je stiglo bar nesto. Saljemo ga i za duplikate,
        // inace bi RTU stalno ponovo slao isti inflight.
        if (count > 0 && !SendAck(rtu, ackSeq)) return false;

        if (needIntegrity) return true;   // FinishJob ubacuje integrity na pocetak reda
        if (!more) return true;
    }
    return true;   // posle MAX_ROUNDS krugova pusta druge RTU-ove, ostatak u sledecem poll-u
}

// Salje EVENT_REQ i cita odgovor u w->events. Kod greske je RTU vec OFFLINE.
bool Master::RequestEvents(Worker* w, RtuState* rtu, MsgHeader* resp, uint16_t* count, uint32_t* lost) {
    if (!Request(w, rtu, MSG_EVENT_REQ, MSG_EVENT_RESP, resp)) return false;
    if (!DecodeEventResp(w->recvBuf, resp->length, lost, w->events, MAX_EVENTS_PER_RESP, count)) {
        GoOffline(rtu, FAIL_PROTOCOL, "neispravan EVENT_RESP");
        return false;
    }
    for (uint16_t i = 0; i < *count; ++i) {
        if (w->events[i].pointId >= rtu->pointCount) {
            GoOffline(rtu, FAIL_PROTOCOL, "point_id van opsega (proveri --analog/--digital)");
            return false;
        }
    }
    return true;
}

void Master::FailNet(RtuState* rtu, NetResult r, const char* what) {
    char reason[96];
    if (r == NET_TIMEOUT) {
        snprintf(reason, sizeof(reason), "timeout, nema %s za %u ms", what, opt.timeoutMs);
        GoOffline(rtu, FAIL_TIMEOUT, reason);
    }
    else if (r == NET_CLOSED) {
        snprintf(reason, sizeof(reason), "RTU zatvorio vezu (%s)", what);
        GoOffline(rtu, FAIL_DISCONNECT, reason);
    }
    else if (r == NET_BAD_MSG) {
        snprintf(reason, sizeof(reason), "neispravno zaglavlje (%s)", what);
        GoOffline(rtu, FAIL_PROTOCOL, reason);
    }
    else {
        snprintf(reason, sizeof(reason), "greska soketa (%s)", what);
        GoOffline(rtu, FAIL_DISCONNECT, reason);
    }
}

// Zatvara vezu i prebacuje RTU u OFFLINE. Uvek ispisuje jednu liniju sa razlogom
// (odgovor asistenta: zatvaranje veze se upisuje u log).
void Master::GoOffline(RtuState* rtu, FailKind kind, const char* reason) {
    rtu->conn.Close();   // soket koristi samo ovaj TW (drzi busy), lokot ne treba
    uint64_t now = NowMonoMs();
    uint32_t waitMs;
    {
        ScopedLock g(rtu->cs);
        if (kind == FAIL_TIMEOUT) rtu->c.timeouts++;
        else if (kind == FAIL_DISCONNECT) rtu->c.disconnects++;
        else rtu->c.protocolErrors++;
        rtu->online = false;
        rtu->integrityDue = false;   // posle reconnect-a ionako ide integrity
        rtu->ovfAtMs = 0;
        rtu->MarkCommLostLocked();
        rtu->reconnectAtMs = now + rtu->backoffMs;
        waitMs = rtu->backoffMs;
    }
    LogColor(LOG_RED, "RTU %u OFFLINE (%s), reconnect za %u ms\n", rtu->id, reason, waitMs);
}

// ------------------------------------------------------------------------
// TI - ispis stanja (6.5)
// ------------------------------------------------------------------------

void Master::PrinterLoop() {
    uint64_t last = NowMonoMs();
    while (!shutdown.Wait(PRINT_MS)) {
        uint64_t now = NowMonoMs();
        PrintOnce(now - last);
        last = now;
    }
}

// Dodaje brojace jednog RTU-a u zbir
static void AddCounters(RtuCounters* sum, const RtuCounters& c) {
    sum->received += c.received;
    sum->duplicates += c.duplicates;
    sum->gapLost += c.gapLost;
    sum->timeouts += c.timeouts;
    sum->disconnects += c.disconnects;
    sum->protocolErrors += c.protocolErrors;
    sum->connectFails += c.connectFails;
    sum->eventPolls += c.eventPolls;
    sum->integrityPolls += c.integrityPolls;
    sum->ovfSeen += c.ovfSeen;
    sum->rtuLost += c.rtuLost;
    sum->latSumMs += c.latSumMs;
    sum->latCount += c.latCount;
    if (c.latMaxMs > sum->latMaxMs) sum->latMaxMs = c.latMaxMs;
    if (c.ovfToIntMaxMs > sum->ovfToIntMaxMs) sum->ovfToIntMaxMs = c.ovfToIntMaxMs;
}

// Ispisuje brojace u tri reda. Zuto = bilo je gubitaka, crveno = bilo je gresaka.
static void PrintCounters(const RtuCounters& c) {
    bool loss = c.gapLost > 0 || c.ovfSeen > 0;
    LogColor(loss ? LOG_YELLOW : LOG_WHITE,
        "  dogadjaji: received=%llu dup=%llu gapLost=%llu ovf=%llu rtuLost=%u\n",
        c.received, c.duplicates, c.gapLost, c.ovfSeen, c.rtuLost);

    Log("  prozivke:  eventPolls=%llu integrity=%llu lat_avg=%llu ms lat_max=%llu ms ovf->int_max=%llu ms\n",
        c.eventPolls, c.integrityPolls, c.latCount ? c.latSumMs / c.latCount : 0,
        c.latMaxMs, c.ovfToIntMaxMs);

    bool errors = c.timeouts > 0 || c.disconnects > 0 || c.protocolErrors > 0 || c.connectFails > 0;
    LogColor(errors ? LOG_RED : LOG_WHITE,
        "  greske:    timeouts=%llu disconnects=%llu protocolErrors=%llu connectFails=%llu\n",
        c.timeouts, c.disconnects, c.protocolErrors, c.connectFails);
}

void Master::PrintOnce(uint64_t intervalMs) {
    RtuCounters sum;
    memset(&sum, 0, sizeof(sum));
    uint32_t onlineCount = 0;

    if (!opt.summary) {
        LogColor(LOG_CYAN, "\n=== t=%llu s, red poslova: %u ===\n", (NowMonoMs() - startMs) / 1000, queue.Count());
    }

    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        RtuState* rtu = all[i];
        RtuCounters c;
        bool online;
        uint32_t lastSeq;

        // Pod lokotom samo kopija, ispis je posle (printf je spor).
        {
            ScopedLock g(rtu->cs);
            c = rtu->c;
            online = rtu->online;
            lastSeq = rtu->lastSeq;
            // Ovde se prikazuje kasnjenje od proslog ispisa, a ne od starta
            c.latSumMs = rtu->latSumIntervalMs;
            c.latCount = rtu->latCountInterval;
            c.latMaxMs = rtu->latMaxIntervalMs;
            rtu->latSumIntervalMs = 0;
            rtu->latCountInterval = 0;
            rtu->latMaxIntervalMs = 0;
            if (!opt.summary) {
                memcpy(printPoints, rtu->points, rtu->pointCount * sizeof(MasterPoint));
            }
        }

        if (online) onlineCount++;
        AddCounters(&sum, c);

        if (!opt.summary) {
            LogColor(online ? LOG_GREEN : LOG_RED, "RTU %u %s lastSeq=%u\n",
                rtu->id, online ? "ONLINE" : "OFFLINE", lastSeq);
            PrintCounters(c);
            PrintPoints(rtu);
        }
    }

    uint64_t perSec = intervalMs ? (sum.received - lastReceivedTotal) * 1000 / intervalMs : 0;
    lastReceivedTotal = sum.received;

    // zeleno = svi su povezani, crveno = nijedan, zuto = neki nisu
    WORD color = LOG_YELLOW;
    if (onlineCount == opt.rtuCount) color = LOG_GREEN;
    else if (onlineCount == 0) color = LOG_RED;
    LogColor(color, "SUMMARY online=%u/%u queue=%u ev/s=%llu\n", onlineCount, opt.rtuCount, queue.Count(), perSec);
    PrintCounters(sum);
}

// Tacke po 5 u redu: A3=12.40 G, D1=1 G. Cita kopiju iz printPoints.
void Master::PrintPoints(RtuState* rtu) {
    char line[512];
    int pos = 0;
    int inLine = 0;       // koliko je tacaka vec u ovom redu
    bool good = true;     // da li su sve tacke u redu GOOD

    for (uint32_t p = 0; p < rtu->pointCount; ++p) {
        const MasterPoint& mp = printPoints[p];
        bool analog = p < rtu->analogCount;
        char text[64];
        if (analog) {
            snprintf(text, sizeof(text), "A%u=%.2f %c", p, mp.value, QualityLetter(mp.quality));
        }
        else {
            snprintf(text, sizeof(text), "D%u=%d %c", p - rtu->analogCount,
                mp.value != 0.0f ? 1 : 0, QualityLetter(mp.quality));
        }
        pos += snprintf(line + pos, sizeof(line) - pos, "  %-14s", text);   // dopuna razmacima, da kolone budu poravnate
        if (mp.quality != QUALITY_GOOD) good = false;
        inLine++;

        // Red je gotov kad ima 5 tacaka, i na kraju analognih i digitalnih
        if (inLine == 5 || p + 1 == rtu->analogCount || p + 1 == rtu->pointCount) {
            WORD color = analog ? LOG_WHITE : LOG_CYAN;
            if (!good) color = LOG_GRAY;
            LogColor(color, "%s\n", line);
            pos = 0;
            inLine = 0;
            good = true;
        }
    }
}

void Master::PrintFinal() {
    RtuCounters sum;
    memset(&sum, 0, sizeof(sum));
    LogColor(LOG_CYAN, "\n=== Konacni brojaci ===\n");
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        RtuState* rtu = all[i];
        RtuCounters c;
        uint32_t lastSeq;
        {
            ScopedLock g(rtu->cs);
            c = rtu->c;
            lastSeq = rtu->lastSeq;
        }
        AddCounters(&sum, c);
        if (!opt.summary) {
            LogColor(LOG_CYAN, "FINAL RTU id=%u lastSeq=%u\n", rtu->id, lastSeq);
            PrintCounters(c);
        }
    }
    LogColor(LOG_CYAN, "FINAL rtu=%u\n", opt.rtuCount);
    PrintCounters(sum);
}
