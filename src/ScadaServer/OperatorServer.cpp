#include "OperatorServer.h"
#include "Common/Log.h"
#include "Common/Time.h"
#include "Protocol/MsgIO.h"

// Konstante iz plana (7.2, 7.3)
static const uint32_t ACCEPT_TIMEOUT_MS = 500;   // TK izmedju provera shutdown-a
static const uint32_t HELLO_TIMEOUT_MS = 2000;   // koliko se ceka OP_HELLO
static const uint32_t HELLO_STEP_MS = 100;       // korak cekanja, izmedju provera shutdown-a
static const uint32_t SEND_TIMEOUT_MS = 500;     // spor operater se izbacuje
static const uint32_t SEND_BUFFER = 65536;       // manji bafer: spor operater se ranije primeti
static const uint32_t NOTIFY_MS = 1000;          // period slanja promena

static PointRecord ToRecord(uint32_t pointId, const MasterPoint& mp) {
    PointRecord p;
    p.pointId = (uint16_t)pointId;
    p.type = mp.type;
    p.quality = mp.quality;
    p.value = mp.value;
    p.timeMs = mp.timeMs;
    return p;
}

// ------------------------------------------------------------------------
// Pravljenje i gasenje
// ------------------------------------------------------------------------

OperatorServer::OperatorServer(const MasterOptions& options, RtuState** rtus, Event& shutdownEvent)
    : opt(options), all(rtus), shutdown(shutdownEvent) {
    uint32_t pointsPerRtu = opt.analogCount + opt.digitalCount;
    nextId = 1;
    current = new Operator * [opt.maxOperators];
    currentCount = 0;
    changes = new ChangeRecord[(size_t)opt.rtuCount * pointsPerRtu];
    changeCount = 0;
    points = new PointRecord[pointsPerRtu];
    lastOnline = new bool[opt.rtuCount];
    statusChanged = new bool[opt.rtuCount];
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        lastOnline[i] = false;
        statusChanged[i] = false;
    }
    sendBuf = new uint8_t[MAX_PAYLOAD];
}

OperatorServer::~OperatorServer() {
    delete[] current;
    delete[] changes;
    delete[] points;
    delete[] lastOnline;
    delete[] statusChanged;
    delete[] sendBuf;
}

bool OperatorServer::Start() {
    if (listener.Listen((uint16_t)opt.opPort) != NET_OK) {
        LogColor(LOG_RED, "Operateri: ne mogu da otvorim port %u (da li vec radi drugi master?)\n", opt.opPort);
        return false;
    }
    if (!acceptThread.Start(AcceptEntry, this)) {
        LogColor(LOG_RED, "Operateri: ne mogu da pokrenem TK\n");
        return false;
    }
    if (!notifyThread.Start(NotifyEntry, this)) {
        LogColor(LOG_RED, "Operateri: ne mogu da pokrenem TN\n");
        return false;
    }
    LogColor(LOG_CYAN, "Operateri: port %u, najvise %u\n", opt.opPort, opt.maxOperators);
    return true;
}

bool OperatorServer::Stop(uint32_t timeoutMs) {
    uint64_t t0 = NowMonoMs();
    bool ok = true;
    if (!acceptThread.Join(timeoutMs)) {
        LogColor(LOG_RED, "Gasenje: TK nije zavrsila\n");
        ok = false;
    }
    uint64_t elapsed = NowMonoMs() - t0;
    uint32_t left = elapsed >= timeoutMs ? 0 : (uint32_t)(timeoutMs - elapsed);
    if (!notifyThread.Join(left)) {
        LogColor(LOG_RED, "Gasenje: TN nije zavrsila\n");
        ok = false;
    }
    if (!ok) return false;

    // Niti su zavrsile, pa main sme da zatvori veze i obrise operatere
    listener.Close();
    CopyOperators();
    for (uint32_t i = 0; i < currentCount; ++i) RemoveOperator(current[i]);
    return true;
}

void OperatorServer::AcceptEntry(void* arg) { ((OperatorServer*)arg)->AcceptLoop(); }
void OperatorServer::NotifyEntry(void* arg) { ((OperatorServer*)arg)->NotifyLoop(); }

// ------------------------------------------------------------------------
// TK - prijava operatera (7.2)
// ------------------------------------------------------------------------

void OperatorServer::AcceptLoop() {
    Operator* op = new Operator;   // objekat za sledecu prijavu
    while (!shutdown.Wait(0)) {
        NetResult r = listener.Accept(&op->conn, ACCEPT_TIMEOUT_MS);
        if (r == NET_TIMEOUT) continue;
        if (r != NET_OK) {
            shutdown.Wait(ACCEPT_TIMEOUT_MS);   // da se ne vrti u prazno kod greske
            continue;
        }
        if (AddOperator(op)) op = new Operator;  // stari je sada u listi
        else op->conn.Close();
    }
    delete op;
}

// Ceka OP_HELLO i dodaje operatera u listu. Vraca false ako je odbijen.
// TK nikad nista ne salje: na jednom soketu uvek pise samo TN.
bool OperatorServer::AddOperator(Operator* op) {
    // Cekamo u kratkim koracima, da TK i tokom cekanja izadje za <= 500 ms (plan 8.1)
    uint64_t start = NowMonoMs();
    NetResult r = NET_TIMEOUT;
    while (r == NET_TIMEOUT && NowMonoMs() - start < HELLO_TIMEOUT_MS) {
        if (shutdown.Wait(0)) return false;
        r = op->conn.WaitReadable(HELLO_STEP_MS);
    }
    MsgHeader h = MakeHeader(0, 0, 0, 0);
    if (r == NET_OK) r = RecvMsg(op->conn, &h, NULL, 0, HELLO_STEP_MS);
    if (r != NET_OK || h.type != MSG_OP_HELLO) {
        if (!shutdown.Wait(0)) LogColor(LOG_YELLOW, "Operater odbijen: nije poslao OP_HELLO\n");
        return false;
    }

    op->conn.SetNoDelay();
    op->conn.SetSendTimeout(SEND_TIMEOUT_MS);
    op->conn.SetSendBuffer(SEND_BUFFER);
    op->id = nextId;
    op->needSnapshot = true;

    uint32_t count;
    {
        ScopedLock g(opCs);
        count = list.Count();
        if (count < opt.maxOperators) list.PushFront(op);
    }
    // Od ovog mesta op pripada TN-u i ne sme vise da se koristi ovde.
    if (count >= opt.maxOperators) {
        LogColor(LOG_YELLOW, "Operater odbijen: vec ih je %u (--max-operators)\n", count);
        return false;
    }
    LogColor(LOG_GREEN, "Operater %u povezan (ukupno %u)\n", nextId, count + 1);
    nextId++;
    return true;
}

// ------------------------------------------------------------------------
// TN - slanje promena (7.3)
// ------------------------------------------------------------------------

void OperatorServer::NotifyLoop() {
    while (!shutdown.Wait(NOTIFY_MS)) {
        CollectChanges();
        CopyOperators();
        // Slanje ide bez ijednog lokota. Pokazivaci vaze jer operatere brise samo TN.
        for (uint32_t i = 0; i < currentCount; ++i) {
            if (shutdown.Wait(0)) return;
            if (!SendToOperator(current[i])) RemoveOperator(current[i]);
        }
    }
}

// Kupi sve tacke sa dirty = true i brise dirty. Radi se i kad nema operatera,
// jer novi operater ionako prvo dobija ceo snimak.
void OperatorServer::CollectChanges() {
    changeCount = 0;
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        RtuState* rtu = all[i];
        ScopedLock g(rtu->cs);
        statusChanged[i] = (rtu->online != lastOnline[i]);
        lastOnline[i] = rtu->online;
        for (uint32_t p = 0; p < rtu->pointCount; ++p) {
            if (!rtu->points[p].dirty) continue;
            rtu->points[p].dirty = false;
            changes[changeCount].rtuId = rtu->id;
            changes[changeCount].point = ToRecord(p, rtu->points[p]);
            changeCount++;
        }
    }
}

// Vraca false ako operatera treba izbaciti.
bool OperatorServer::SendToOperator(Operator* op) {
    // Posle OP_HELLO operater nista ne salje. Ako ima sta da se procita,
    // to znaci da je zatvorio vezu (ili krsi protokol).
    if (op->conn.WaitReadable(0) != NET_TIMEOUT) {
        LogColor(LOG_YELLOW, "Operater %u: veza zatvorena\n", op->id);
        return false;
    }
    if (op->needSnapshot) {
        // Snimak je noviji od promena iz ovog kruga, pa se one njemu ne salju.
        if (!SendSnapshot(op)) return false;
        op->needSnapshot = false;
        return true;
    }
    return SendChanges(op);
}

// Po jedan OP_SNAPSHOT za svaki RTU
bool OperatorServer::SendSnapshot(Operator* op) {
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        if (shutdown.Wait(0)) return true;
        RtuState* rtu = all[i];
        bool online;
        {
            ScopedLock g(rtu->cs);
            online = rtu->online;
            for (uint32_t p = 0; p < rtu->pointCount; ++p) points[p] = ToRecord(p, rtu->points[p]);
        }
        uint32_t len = EncodeOpSnapshot(online, points, (uint16_t)rtu->pointCount, sendBuf, MAX_PAYLOAD);
        if (!Send(op, MSG_OP_SNAPSHOT, rtu->id, len)) return false;
    }
    return true;
}

// Prvo promene ONLINE/OFFLINE, pa promene tacaka u porukama od najvise MAX_CHANGES
bool OperatorServer::SendChanges(Operator* op) {
    for (uint32_t i = 0; i < opt.rtuCount; ++i) {
        if (!statusChanged[i]) continue;
        uint32_t len = EncodeOpRtuStatus(lastOnline[i], sendBuf, MAX_PAYLOAD);
        if (!Send(op, MSG_OP_RTU_STATUS, all[i]->id, len)) return false;
    }
    for (uint32_t from = 0; from < changeCount; from += MAX_CHANGES) {
        uint32_t left = changeCount - from;
        uint16_t n = left > MAX_CHANGES ? MAX_CHANGES : (uint16_t)left;
        uint32_t len = EncodeOpChanges(changes + from, n, sendBuf, MAX_PAYLOAD);
        if (!Send(op, MSG_OP_CHANGES, 0, len)) return false;
    }
    return true;
}

// Salje jednu poruku iz sendBuf-a. Ako ne uspe, operater se izbacuje.
bool OperatorServer::Send(Operator* op, uint8_t type, uint16_t rtuId, uint32_t len) {
    MsgHeader h = MakeHeader(type, 0, rtuId, 0);
    NetResult r = SendMsg(op->conn, h, sendBuf, len);
    if (r == NET_OK) return true;
    if (r == NET_TIMEOUT) LogColor(LOG_RED, "Operater %u izbacen: ne cita podatke (send timeout)\n", op->id);
    else LogColor(LOG_RED, "Operater %u: veza prekinuta\n", op->id);
    return false;
}

void OperatorServer::AddToArray(Operator* op, void* ctx) {
    OperatorServer* self = (OperatorServer*)ctx;
    self->current[self->currentCount] = op;
    self->currentCount++;
}

void OperatorServer::CopyOperators() {
    ScopedLock g(opCs);
    currentCount = 0;
    list.ForEach(AddToArray, this);
}

void OperatorServer::RemoveOperator(Operator* op) {
    {
        ScopedLock g(opCs);
        list.Remove(op);
    }
    delete op;   // destruktor TcpConnection zatvara soket
}
