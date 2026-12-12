#include "TestFramework.h"
#include "Net/TcpConnection.h"
#include "Net/TcpListener.h"
#include "Protocol/Messages.h"
#include "Protocol/MsgIO.h"

static bool MakePair2(TcpListener& listener, TcpConnection& client, TcpConnection& server) {
    if (listener.Listen(0) != NET_OK) return false;
    if (client.Connect("127.0.0.1", listener.Port(), 1000) != NET_OK) return false;
    if (listener.Accept(&server, 1000) != NET_OK) return false;
    client.SetNoDelay();
    server.SetNoDelay();
    return true;
}

static EventRecord g_ev[500];
static EventRecord g_evOut[500];
static uint8_t g_send[MAX_PAYLOAD];
static uint8_t g_recv[MAX_PAYLOAD];

// ceo event poll: EVENT_REQ -> EVENT_RESP sa 500 dogadjaja -> ACK
TEST(Msg_EventPoll) {
    TcpListener l;
    TcpConnection master;
    TcpConnection rtu;
    ASSERT_TRUE(MakePair2(l, master, rtu));

    // master salje EVENT_REQ
    MsgHeader req;
    req.type = MSG_EVENT_REQ;
    req.flags = 0;
    req.rtuId = 3;
    req.msgSeq = 10;
    req.length = 0;
    ASSERT_EQ(SendMsg(master, req, NULL, 0), NET_OK);

    // RTU prima zahtev
    MsgHeader h;
    ASSERT_EQ(RecvMsg(rtu, &h, g_recv, MAX_PAYLOAD, 1000), NET_OK);
    ASSERT_EQ(h.type, MSG_EVENT_REQ);
    ASSERT_EQ(h.msgSeq, 10);
    ASSERT_EQ(h.length, 0);

    // RTU odgovara sa 500 dogadjaja, isti msg_seq
    for (uint32_t i = 0; i < 500; i++) {
        g_ev[i].seq = i + 1;
        g_ev[i].pointId = (uint16_t)(i % 40);
        g_ev[i].type = 0;
        g_ev[i].quality = 0;
        g_ev[i].value = (float)i;
        g_ev[i].timeMs = 1700000000000ULL + i;
    }
    uint32_t n = EncodeEventResp(7, g_ev, 500, g_send, MAX_PAYLOAD);
    ASSERT_EQ(n, 10006);
    MsgHeader resp;
    resp.type = MSG_EVENT_RESP;
    resp.flags = FLAG_MORE;
    resp.rtuId = 3;
    resp.msgSeq = h.msgSeq;
    resp.length = 0;  // SendMsg ga sam postavi
    ASSERT_EQ(SendMsg(rtu, resp, g_send, n), NET_OK);

    // master prima i dekodira
    ASSERT_EQ(RecvMsg(master, &h, g_recv, MAX_PAYLOAD, 1000), NET_OK);
    ASSERT_EQ(h.type, MSG_EVENT_RESP);
    ASSERT_EQ(h.rtuId, 3);
    ASSERT_EQ(h.msgSeq, 10);
    ASSERT_EQ(h.flags, FLAG_MORE);
    uint32_t lost = 0;
    uint16_t count = 0;
    ASSERT_TRUE(DecodeEventResp(g_recv, h.length, &lost, g_evOut, 500, &count));
    ASSERT_EQ(lost, 7);
    ASSERT_EQ(count, 500);
    ASSERT_EQ(g_evOut[499].seq, 500);

    // master salje ACK(500)
    uint32_t an = EncodeAck(g_evOut[count - 1].seq, g_send, MAX_PAYLOAD);
    MsgHeader ack;
    ack.type = MSG_ACK;
    ack.flags = 0;
    ack.rtuId = 3;
    ack.msgSeq = 11;
    ack.length = 0;
    ASSERT_EQ(SendMsg(master, ack, g_send, an), NET_OK);
    ASSERT_EQ(RecvMsg(rtu, &h, g_recv, MAX_PAYLOAD, 1000), NET_OK);
    uint32_t lastSeq = 0;
    ASSERT_EQ(h.type, MSG_ACK);
    ASSERT_TRUE(DecodeAck(g_recv, h.length, &lastSeq));
    ASSERT_EQ(lastSeq, 500);
}

TEST(Msg_BadType) {
    TcpListener l;
    TcpConnection a;
    TcpConnection b;
    ASSERT_TRUE(MakePair2(l, a, b));
    // rucno posaljemo zaglavlje sa nepoznatim tipom
    MsgHeader h;
    h.type = 0x55;
    h.flags = 0;
    h.rtuId = 1;
    h.msgSeq = 1;
    h.length = 0;
    uint8_t raw[HEADER_SIZE];
    EncodeHeader(h, raw);
    ASSERT_EQ(a.SendAll(raw, HEADER_SIZE), NET_OK);
    ASSERT_EQ(RecvMsg(b, &h, g_recv, MAX_PAYLOAD, 1000), NET_BAD_MSG);
}

TEST(Msg_TooLong) {
    TcpListener l;
    TcpConnection a;
    TcpConnection b;
    ASSERT_TRUE(MakePair2(l, a, b));
    MsgHeader h;
    h.type = MSG_EVENT_RESP;
    h.flags = 0;
    h.rtuId = 1;
    h.msgSeq = 1;
    h.length = MAX_PAYLOAD + 1;
    uint8_t raw[HEADER_SIZE];
    EncodeHeader(h, raw);
    ASSERT_EQ(a.SendAll(raw, HEADER_SIZE), NET_OK);
    ASSERT_EQ(RecvMsg(b, &h, g_recv, MAX_PAYLOAD, 1000), NET_BAD_MSG);
}

TEST(Msg_Timeout) {
    TcpListener l;
    TcpConnection a;
    TcpConnection b;
    ASSERT_TRUE(MakePair2(l, a, b));
    MsgHeader h;
    ASSERT_EQ(RecvMsg(b, &h, g_recv, MAX_PAYLOAD, 100), NET_TIMEOUT);
}

TEST(Msg_PeerClosed) {
    TcpListener l;
    TcpConnection a;
    TcpConnection b;
    ASSERT_TRUE(MakePair2(l, a, b));
    a.Close();
    MsgHeader h;
    ASSERT_EQ(RecvMsg(b, &h, g_recv, MAX_PAYLOAD, 1000), NET_CLOSED);
}

void RunMsgIOTests() {
    RUN_TEST(Msg_EventPoll);
    RUN_TEST(Msg_BadType);
    RUN_TEST(Msg_TooLong);
    RUN_TEST(Msg_Timeout);
    RUN_TEST(Msg_PeerClosed);
}