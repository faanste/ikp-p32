#include "Protocol/MsgIO.h"

NetResult SendMsg(TcpConnection& conn, MsgHeader h, const uint8_t* payload, uint32_t payloadLen) {
    h.length = payloadLen;
    uint8_t head[HEADER_SIZE];
    EncodeHeader(h, head);
    NetResult r = conn.SendAll(head, HEADER_SIZE);
    if (r != NET_OK) return r;
    if (payloadLen > 0) {
        r = conn.SendAll(payload, payloadLen);
    }
    return r;
}

NetResult RecvMsg(TcpConnection& conn, MsgHeader* h, uint8_t* buf, uint32_t cap, uint32_t timeoutMs) {
    uint8_t head[HEADER_SIZE];
    NetResult r = conn.RecvAll(head, HEADER_SIZE, timeoutMs);
    if (r != NET_OK) return r;

    if (!DecodeHeader(head, h)) return NET_BAD_MSG;  // los type ili length
    if (h->length > cap) return NET_BAD_MSG;          // nemamo gde da ga primimo

    if (h->length > 0) {
        r = conn.RecvAll(buf, h->length, timeoutMs);
    }
    return r;
}