#include "Rtu.h"
#include "Common/Time.h"
#include "Common/Log.h"
#include "Protocol/MsgIO.h"
#include <stdlib.h>

Rtu::Rtu(const RtuConfig& c, Event& s) : cfg(c), shutdown(s), points(NULL), pointSnapshot(NULL), inflightCopy(NULL), eventPayload(NULL), integrityPayload(NULL), ring(c.bufferSize), inflight(c.maxEvents), nextSeq(1), randomState((uint32_t)c.id * 2654435761u + GetTickCount()), generated(0), lost(0), overflows(0), acked(0), superseded(0), requests(0), overflow(false), connected(false), started(false) {
    uint32_t total = cfg.analogCount + cfg.digitalCount;
    points = total ? new PointRecord[total] : NULL;
    pointSnapshot = total ? new PointRecord[total] : NULL;
    inflightCopy = new EventRecord[cfg.maxEvents];
    eventPayload = new uint8_t[RESP_START_SIZE + cfg.maxEvents * EVENT_SIZE];
    integrityPayload = new uint8_t[RESP_START_SIZE + total * POINT_SIZE];
    for (uint32_t i = 0; i < total; ++i) { points[i].pointId = (uint16_t)i; points[i].type = i < cfg.analogCount ? 0 : 1; points[i].quality = 0; points[i].value = 0.0f; points[i].timeMs = NowUnixMs(); }
}
Rtu::~Rtu() { delete[] points; delete[] pointSnapshot; delete[] inflightCopy; delete[] eventPayload; delete[] integrityPayload; }
bool Rtu::Start() {
    if ((!points && cfg.analogCount + cfg.digitalCount) || (!pointSnapshot && cfg.analogCount + cfg.digitalCount) || !inflightCopy || !eventPayload || !integrityPayload) return false;
    if (listener.Listen(cfg.port) != NET_OK) { Log("RTU %u: ne mogu da slusam na portu %u\n", cfg.id, cfg.port); return false; }
    started = generatorThread.Start(GeneratorEntry, this);
    if (!started) { listener.Close(); return false; }
    if (!serverThread.Start(ServerEntry, this)) { shutdown.Set(); generatorThread.Join(1000); listener.Close(); started = false; return false; }
    return true;
}
bool Rtu::Join(uint32_t ms) { uint64_t start = NowMonoMs(); bool a = generatorThread.Join(ms); uint64_t elapsed = NowMonoMs() - start; bool b = serverThread.Join(elapsed >= ms ? 0 : (uint32_t)(ms - elapsed)); return a && b; }
uint16_t Rtu::Id() const { return cfg.id; }
uint16_t Rtu::Port() const { return cfg.port; }
void Rtu::GetStats(RtuStats* s) { { ScopedLock g(lock); s->generated=generated; s->lost=lost; s->overflows=overflows; s->acked=acked; s->superseded=superseded; s->requests=requests; s->ringCount=ring.Count(); s->inflightCount=inflight.Count(); s->connected=connected; s->invariant=InvariantLocked(); } if (!s->invariant) Log("INVARIANT FAIL RTU %u generated=%llu acked=%llu lost=%llu superseded=%llu ring=%u inflight=%u\n",cfg.id,s->generated,s->acked,s->lost,s->superseded,s->ringCount,s->inflightCount); }
bool Rtu::InvariantLocked() { return generated == acked + lost + superseded + ring.Count() + inflight.Count(); }
void Rtu::GeneratorEntry(void* p) { ((Rtu*)p)->Generator(); }
void Rtu::ServerEntry(void* p) { ((Rtu*)p)->Server(); }
void Rtu::Generator() {
    uint64_t previous = NowMonoMs(); const uint64_t startMs = previous; double budget = 0.0; uint32_t pointN = cfg.analogCount + cfg.digitalCount;
    while (!shutdown.Wait(10)) {
        uint64_t now = NowMonoMs(), elapsed = now - previous; previous = now;
        uint32_t rate = cfg.rate;
        if (cfg.burst && (now - startMs) % 20000u < 2000u) rate *= cfg.burst;
        budget += (double)rate * elapsed / 1000.0;
        uint32_t n = (uint32_t)budget; if (n > rate) n = rate; budget -= n;
        if (!pointN || !n) continue;
        ScopedLock g(lock);
        for (uint32_t j=0;j<n;++j) {
            randomState ^= randomState << 13; randomState ^= randomState >> 17; randomState ^= randomState << 5;
            uint32_t ix=randomState%pointN; PointRecord& pt=points[ix];
            if (pt.type) pt.value = pt.value == 0.0f ? 1.0f : 0.0f;
            else { int step=(int)(randomState%2001u)-1000; pt.value += (float)step/1000.0f; }
            pt.quality=0; pt.timeMs=NowUnixMs(); EventRecord e; e.seq=nextSeq++; e.pointId=pt.pointId; e.type=pt.type; e.quality=0; e.value=pt.value; e.timeMs=pt.timeMs;
            if (ring.Push(e)) { ++lost; if (!overflow) { overflow=true; ++overflows; } }
        }
        generated += n;
    }
}
void Rtu::Server() {
    uint8_t recvBuf[4];
    while (!shutdown.Wait(0)) {
        TcpConnection conn; NetResult ar=listener.Accept(&conn,500); if (shutdown.Wait(0)) break; if (ar != NET_OK) continue;
        conn.SetNoDelay(); { ScopedLock g(lock); connected=true; }
        while (!shutdown.Wait(0)) {
            NetResult wr=conn.WaitReadable(500); if (shutdown.Wait(0)) break; if (wr==NET_TIMEOUT) continue; if (wr!=NET_OK) break;
            MsgHeader h; NetResult rr=RecvMsg(conn,&h,recvBuf,sizeof(recvBuf),500); if (shutdown.Wait(0)) break;
            if (rr != NET_OK || h.rtuId != cfg.id || (h.type!=MSG_EVENT_REQ && h.type!=MSG_INTEGRITY_REQ && h.type!=MSG_ACK)) break;
            if (h.type==MSG_ACK) { uint32_t seq=0; if (!DecodeAck(recvBuf,h.length,&seq)) break; ScopedLock g(lock); acked += inflight.AckUpTo(seq); continue; }
            bool stall=false; uint64_t lostCopy=0; uint32_t snap=0; uint16_t count=0; uint8_t flags=0;
            { ScopedLock g(lock); ++requests; if (cfg.stallAfter && requests == cfg.stallAfter) stall=true; }
            // Okidanje se desava samo jednom kada broj zahteva dostigne prag; posle pauze veza se zatvara.
            if (stall) { shutdown.Wait(cfg.stallMs); break; }
            if (h.type==MSG_EVENT_REQ) {
                { ScopedLock g(lock); if (inflight.IsEmpty()) ring.MoveTo(inflight,cfg.maxEvents); count=(uint16_t)inflight.CopyTo(inflightCopy,cfg.maxEvents); flags=(overflow?FLAG_OVF:0) | (!ring.IsEmpty()?FLAG_MORE:0); lostCopy=(uint32_t)lost; }
                uint32_t len=EncodeEventResp((uint32_t)lostCopy,inflightCopy,count,eventPayload,RESP_START_SIZE+cfg.maxEvents*EVENT_SIZE);
                MsgHeader out; out.type=MSG_EVENT_RESP; out.flags=flags; out.rtuId=cfg.id; out.msgSeq=h.msgSeq; out.length=0;
                if (!len || SendMsg(conn,out,eventPayload,len)!=NET_OK) break;
            } else {
                uint32_t total=cfg.analogCount+cfg.digitalCount;
                { ScopedLock g(lock); for(uint32_t i=0;i<total;++i) pointSnapshot[i]=points[i]; snap=nextSeq-1; superseded += ring.Clear()+inflight.Clear(); overflow=false; }
                uint32_t len=EncodeIntegrityResp(snap,pointSnapshot,(uint16_t)total,integrityPayload,RESP_START_SIZE+total*POINT_SIZE);
                MsgHeader out; out.type=MSG_INTEGRITY_RESP; out.flags=0; out.rtuId=cfg.id; out.msgSeq=h.msgSeq; out.length=0;
                if (!len || SendMsg(conn,out,integrityPayload,len)!=NET_OK) break;
            }
        }
        conn.Close(); { ScopedLock g(lock); connected=false; }
    }
    listener.Close();
}
