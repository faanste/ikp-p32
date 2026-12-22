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
static const uint32_t CONNECT_TIMEOUT_MS = 1000;  // Connect u RECONNECT poslu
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
        Log("Master: neke niti nisu zavrsile, objekti se ne brisu.\n");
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
            Log("Master: ne mogu da pokrenem TW %u\n", i);
            return false;
        }
        workersStarted++;
    }
    if (!timerThread.Start(TimerEntry, this)) {
        Log("Master: ne mogu da pokrenem TR\n");
        return false;
    }
    if (!printerThread.Start(PrinterEntry, this)) {
        Log("Master: ne mogu da pokrenem TI\n");
        return false;
    }
    if (!operatorServer->Start()) return false;

    Log("Master: %u RTU-ova (%s:%u..%u, ID %u..%u), %u TW, event %u ms, integrity %u ms, timeout %u ms\n",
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
        Log("Gasenje: TR nije zavrsila\n");
        ok = false;
    }
    // 2. Zatvaranje reda budi TW-ove koji cekaju u Pop
    queue.Close();
    for (uint32_t i = 0; i < workersStarted; ++i) {
        if (!workers[i].thread.Join(Remaining(t0, STOP_TIMEOUT_MS))) {
            Log("Gasenje: TW %u nije zavrsila\n", i);
            ok = false;
        }
    }
    // 3. TI (<= 2 s)
    if (!printerThread.Join(Remaining(t0, STOP_TIMEOUT_MS))) {
        Log("Gasenje: TI nije zavrsila\n");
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
    Log("Gasenje: sve niti zavrsene za %llu ms\n", (unsigned long long)(NowMonoMs() - t0));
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
        Log("UPOZORENJE: red poslova nije primio posao za RTU %u\n", rtu->id);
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
            Log("TW %u: posao za nepoznat RTU %u\n", w->index, job.rtuId);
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
            Log("RTU %u: povezivanje na %s:%u nije uspelo (%s), novi pokusaj za %u ms\n",
                rtu->id, opt.rtuHost, rtu->port, r == NET_TIMEOUT ? "timeout" : "odbijeno", waitMs);
        }
        return;
    }

    rtu->conn.SetNoDelay();
    {
        ScopedLock g(rtu->cs);
        rtu->online = true;
        rtu->backoffMs = MIN_BACKOFF_MS;
        rtu->nextEventMs = now + opt.eventMs;
    }
    Log("RTU %u ONLINE (%s:%u)\n", rtu->id, opt.rtuHost, rtu->port);

    // P9: posle svakog povezivanja odmah integrity, u istom poslu.
    // Ovo resava i restart simulatora (seq krece od 1, a master ima stari lastSeq).
    DoIntegrity(w, rtu);
}

// Salje zahtev bez payload-a i ceka odgovor. Proverava type, rtu_id i msg_seq.
// Vraca true ako je stigao ispravan odgovor. Kod greske je RTU vec OFFLINE.
// Vraca false i kad je pocelo gasenje (tada RTU ostaje kakav jeste).
bool Master::Request(Worker* w, RtuState* rtu, uint8_t reqType, uint8_t respType, MsgHeader* resp) {
    MsgHeader h;
    h.type = reqType;
    h.flags = 0;
    h.rtuId = rtu->id;
    h.msgSeq = ++rtu->msgSeq;
    h.length = 0;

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
    MsgHeader h;
    h.type = MSG_ACK;
    h.flags = 0;
    h.rtuId = rtu->id;
    h.msgSeq = ++rtu->msgSeq;
    h.length = 0;
    NetResult r = SendMsg(rtu->conn, h, payload, len);
    if (r != NET_OK) {
        FailNet(rtu, r, "ACK");
        return false;
    }
    return true;
}

bool Master::DoIntegrity(Worker* w, RtuState* rtu) {
    MsgHeader resp;
    if (!Request(w, rtu, MSG_INTEGRITY_REQ, MSG_INTEGRITY_RESP, &resp)) return false;

    uint32_t snapSeq = 0;
    uint16_t count = 0;
    if (!DecodeIntegrityResp(w->recvBuf, resp.length, &snapSeq, w->points, MAX_POINTS, &count)) {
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

    uint64_t now = NowMonoMs();
    uint64_t ovfToInt = 0;
    {
        ScopedLock g(rtu->cs);
        for (uint16_t i = 0; i < count; ++i) {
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
                rtu->id, snapSeq, count, (unsigned long long)ovfToInt);
        }
        else {
            Log("RTU %u: integrity snap_seq=%u (%u tacaka)\n", rtu->id, snapSeq, count);
        }
    }
    return true;
}

bool Master::DoEventPoll(Worker* w, RtuState* rtu) {
    for (uint32_t round = 0; round < MAX_ROUNDS; ++round) {
        if (shutdown.Wait(0)) return false;

        MsgHeader resp;
        if (!Request(w, rtu, MSG_EVENT_REQ, MSG_EVENT_RESP, &resp)) return false;

        uint32_t lost = 0;
        uint16_t count = 0;
        if (!DecodeEventResp(w->recvBuf, resp.length, &lost, w->events, MAX_EVENTS_PER_RESP, &count)) {
            GoOffline(rtu, FAIL_PROTOCOL, "neispravan EVENT_RESP");
            return false;
        }
        for (uint16_t i = 0; i < count; ++i) {
            if (w->events[i].pointId >= rtu->pointCount) {
                GoOffline(rtu, FAIL_PROTOCOL, "point_id van opsega (proveri --analog/--digital)");
                return false;
            }
        }

        uint64_t nowUnix = NowUnixMs();
        uint64_t nowMono = NowMonoMs();
        uint32_t ackSeq = 0;
        bool needIntegrity = false;
        uint64_t gapNow = 0;
        {
            ScopedLock g(rtu->cs);
            rtu->c.eventPolls++;
            rtu->c.rtuLost = lost;
            for (uint16_t i = 0; i < count; ++i) {
                const EventRecord& e = w->events[i];
                if (e.seq <= rtu->lastSeq) {
                    rtu->c.duplicates++;      // vec primljen (ACK nije stigao), samo ga preskacemo
                    continue;
                }
                if (e.seq > rtu->lastSeq + 1) {
                    // P7: rupa u seq, nesto je izgubljeno -> integrity
                    uint64_t gap = (uint64_t)e.seq - rtu->lastSeq - 1;
                    rtu->c.gapLost += gap;
                    gapNow += gap;
                    rtu->integrityDue = true;
                    if (rtu->ovfAtMs == 0) rtu->ovfAtMs = nowMono;
                }
                MasterPoint& p = rtu->points[e.pointId];
                p.value = e.value;
                p.type = e.type;
                p.quality = e.quality;
                p.timeMs = e.timeMs;
                p.dirty = true;
                rtu->lastSeq = e.seq;
                rtu->c.received++;

                // Kasnjenje RTU -> master (isti racunar, isti sat)
                uint64_t d = nowUnix > e.timeMs ? nowUnix - e.timeMs : 0;
                rtu->c.latSumMs += d;
                rtu->c.latCount++;
                if (d > rtu->c.latMaxMs) rtu->c.latMaxMs = d;
                rtu->latSumIntervalMs += d;
                rtu->latCountInterval++;
                if (d > rtu->latMaxIntervalMs) rtu->latMaxIntervalMs = d;
            }
            if (resp.flags & FLAG_OVF) {
                rtu->c.ovfSeen++;
                rtu->integrityDue = true;
                if (rtu->ovfAtMs == 0) rtu->ovfAtMs = nowMono;
            }
            ackSeq = rtu->lastSeq;
            needIntegrity = rtu->integrityDue;
        }

        if (gapNow != 0 && !opt.summary) {
            Log("RTU %u: rupa u seq, izgubljeno %llu dogadjaja -> integrity\n", rtu->id, (unsigned long long)gapNow);
        }
        if ((resp.flags & FLAG_OVF) && !opt.summary) {
            Log("RTU %u: OVF (RTU javlja lost=%u) -> integrity\n", rtu->id, lost);
        }

        // P6: ACK samo ako je stiglo bar nesto. Saljemo ga i za duplikate,
        // inace bi RTU stalno ponovo slao isti inflight.
        if (count > 0 && !SendAck(rtu, ackSeq)) return false;

        if (needIntegrity) return true;               // FinishJob ubacuje integrity na pocetak reda
        if ((resp.flags & FLAG_MORE) == 0) return true;
        // MORE: odmah novi EVENT_REQ, u istom poslu
    }
    return true;   // posle MAX_ROUNDS krugova pusta druge RTU-ove, ostatak u sledecem poll-u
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
    Log("RTU %u OFFLINE (%s), reconnect za %u ms\n", rtu->id, reason, waitMs);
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

void Master::PrintOnce(uint64_t intervalMs) {
    RtuCounters sum;
    memset(&sum, 0, sizeof(sum));
    uint32_t onlineCount = 0;
    uint64_t latSum = 0, latCount = 0, latMax = 0;

    if (!opt.summary) {
        Log("=== t=%llu s, red poslova: %u ===\n",
            (unsigned long long)((NowMonoMs() - startMs) / 1000), queue.Count());
    }

    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        RtuState* rtu = all[i];
        RtuCounters c;
        bool online;
        uint32_t lastSeq;
        uint64_t iSum, iCount, iMax;

        // Pod lokotom samo kopija, ispis je posle (printf je spor).
        {
            ScopedLock g(rtu->cs);
            c = rtu->c;
            online = rtu->online;
            lastSeq = rtu->lastSeq;
            iSum = rtu->latSumIntervalMs;
            iCount = rtu->latCountInterval;
            iMax = rtu->latMaxIntervalMs;
            rtu->latSumIntervalMs = 0;
            rtu->latCountInterval = 0;
            rtu->latMaxIntervalMs = 0;
            if (!opt.summary) {
                memcpy(printPoints, rtu->points, rtu->pointCount * sizeof(MasterPoint));
            }
        }

        if (online) onlineCount++;
        sum.received += c.received;
        sum.duplicates += c.duplicates;
        sum.gapLost += c.gapLost;
        sum.timeouts += c.timeouts;
        sum.disconnects += c.disconnects;
        sum.protocolErrors += c.protocolErrors;
        sum.connectFails += c.connectFails;
        sum.eventPolls += c.eventPolls;
        sum.integrityPolls += c.integrityPolls;
        sum.ovfSeen += c.ovfSeen;
        sum.rtuLost += c.rtuLost;
        if (c.ovfToIntMaxMs > sum.ovfToIntMaxMs) sum.ovfToIntMaxMs = c.ovfToIntMaxMs;
        latSum += iSum;
        latCount += iCount;
        if (iMax > latMax) latMax = iMax;

        if (opt.summary) continue;

        Log("RTU %u %s lastSeq=%u rcv=%llu dup=%llu gap=%llu to=%llu disc=%llu perr=%llu "
            "ev=%llu int=%llu ovf=%llu rtuLost=%u lat_avg=%llu ms lat_max=%llu ms\n",
            rtu->id, online ? "ONLINE" : "OFFLINE", lastSeq,
            (unsigned long long)c.received, (unsigned long long)c.duplicates,
            (unsigned long long)c.gapLost, (unsigned long long)c.timeouts,
            (unsigned long long)c.disconnects, (unsigned long long)c.protocolErrors,
            (unsigned long long)c.eventPolls, (unsigned long long)c.integrityPolls,
            (unsigned long long)c.ovfSeen, c.rtuLost,
            (unsigned long long)(iCount ? iSum / iCount : 0), (unsigned long long)iMax);

        // Tacke po 5 u redu: A3=12.40 G, D1=1 G
        char line[256];
        int pos = 0;
        for (uint32_t p = 0; p < rtu->pointCount; ++p) {
            const MasterPoint& mp = printPoints[p];
            int n;
            if (p < rtu->analogCount) {
                n = snprintf(line + pos, sizeof(line) - pos, "  A%u=%.2f %c", p, mp.value, QualityLetter(mp.quality));
            }
            else {
                n = snprintf(line + pos, sizeof(line) - pos, "  D%u=%d %c", p - rtu->analogCount,
                    mp.value != 0.0f ? 1 : 0, QualityLetter(mp.quality));
            }
            if (n > 0) pos += n;
            if (pos >= (int)sizeof(line)) pos = (int)sizeof(line) - 1;
            if ((p + 1) % 5 == 0 || p + 1 == rtu->pointCount) {
                Log("%s\n", line);
                pos = 0;
                line[0] = 0;
            }
        }
    }

    uint64_t perSec = intervalMs ? (sum.received - lastReceivedTotal) * 1000 / intervalMs : 0;
    lastReceivedTotal = sum.received;

    Log("SUMMARY online=%u/%u queue=%u ev/s=%llu received=%llu dup=%llu gapLost=%llu timeouts=%llu "
        "disconnects=%llu protocolErrors=%llu connectFails=%llu eventPolls=%llu integrity=%llu ovf=%llu "
        "lat_avg=%llu ms lat_max=%llu ms ovf->int_max=%llu ms\n",
        onlineCount, opt.rtuCount, queue.Count(), (unsigned long long)perSec,
        (unsigned long long)sum.received, (unsigned long long)sum.duplicates,
        (unsigned long long)sum.gapLost, (unsigned long long)sum.timeouts,
        (unsigned long long)sum.disconnects, (unsigned long long)sum.protocolErrors,
        (unsigned long long)sum.connectFails, (unsigned long long)sum.eventPolls,
        (unsigned long long)sum.integrityPolls, (unsigned long long)sum.ovfSeen,
        (unsigned long long)(latCount ? latSum / latCount : 0), (unsigned long long)latMax,
        (unsigned long long)sum.ovfToIntMaxMs);
}

void Master::PrintFinal() {
    RtuCounters sum;
    memset(&sum, 0, sizeof(sum));
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        RtuState* rtu = all[i];
        RtuCounters c;
        uint32_t lastSeq;
        {
            ScopedLock g(rtu->cs);
            c = rtu->c;
            lastSeq = rtu->lastSeq;
        }
        sum.received += c.received;
        sum.duplicates += c.duplicates;
        sum.gapLost += c.gapLost;
        sum.timeouts += c.timeouts;
        sum.disconnects += c.disconnects;
        sum.protocolErrors += c.protocolErrors;
        sum.connectFails += c.connectFails;
        sum.eventPolls += c.eventPolls;
        sum.integrityPolls += c.integrityPolls;
        sum.ovfSeen += c.ovfSeen;
        sum.latSumMs += c.latSumMs;
        sum.latCount += c.latCount;
        if (c.latMaxMs > sum.latMaxMs) sum.latMaxMs = c.latMaxMs;
        if (c.ovfToIntMaxMs > sum.ovfToIntMaxMs) sum.ovfToIntMaxMs = c.ovfToIntMaxMs;

        if (!opt.summary) {
            Log("FINAL RTU id=%u lastSeq=%u received=%llu duplicates=%llu gapLost=%llu timeouts=%llu "
                "disconnects=%llu protocolErrors=%llu integrity=%llu ovf=%llu lat_avg=%llu lat_max=%llu\n",
                rtu->id, lastSeq, (unsigned long long)c.received, (unsigned long long)c.duplicates,
                (unsigned long long)c.gapLost, (unsigned long long)c.timeouts,
                (unsigned long long)c.disconnects, (unsigned long long)c.protocolErrors,
                (unsigned long long)c.integrityPolls, (unsigned long long)c.ovfSeen,
                (unsigned long long)(c.latCount ? c.latSumMs / c.latCount : 0),
                (unsigned long long)c.latMaxMs);
        }
    }
    Log("FINAL rtu=%u received=%llu duplicates=%llu gapLost=%llu timeouts=%llu disconnects=%llu "
        "protocolErrors=%llu connectFails=%llu eventPolls=%llu integrity=%llu ovf=%llu "
        "lat_avg=%llu lat_max=%llu ovf->int_max=%llu\n",
        opt.rtuCount, (unsigned long long)sum.received, (unsigned long long)sum.duplicates,
        (unsigned long long)sum.gapLost, (unsigned long long)sum.timeouts,
        (unsigned long long)sum.disconnects, (unsigned long long)sum.protocolErrors,
        (unsigned long long)sum.connectFails, (unsigned long long)sum.eventPolls,
        (unsigned long long)sum.integrityPolls, (unsigned long long)sum.ovfSeen,
        (unsigned long long)(sum.latCount ? sum.latSumMs / sum.latCount : 0),
        (unsigned long long)sum.latMaxMs, (unsigned long long)sum.ovfToIntMaxMs);
}