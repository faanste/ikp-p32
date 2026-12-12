#include <windows.h>  // za Sleep
#include "TestFramework.h"
#include "Net/TcpConnection.h"
#include "Net/TcpListener.h"
#include "Common/Thread.h"
#include "Common/Time.h"

// Napravi par povezanih soketa na loopback-u: client <-> server.
// Port 0 = sistem bira slobodan port, pa se testovi ne sudaraju.
static bool MakePair(TcpListener& listener, TcpConnection& client, TcpConnection& server) {
    if (listener.Listen(0) != NET_OK) return false;
    if (client.Connect("127.0.0.1", listener.Port(), 1000) != NET_OK) return false;
    if (listener.Accept(&server, 1000) != NET_OK) return false;
    return true;
}

// podaci za nit koja salje
struct SendJob {
    TcpConnection* conn;
    uint8_t* data;
    uint32_t size;
    bool oneByte;  // true = salje bajt po bajt
};

static void SenderThread(void* arg) {
    SendJob* job = (SendJob*)arg;
    if (job->oneByte) {
        for (uint32_t i = 0; i < job->size; i++) {
            job->conn->SendAll(job->data + i, 1);
            if (i % 10 == 0) Sleep(1);  // da bajtovi stizu u vise delova
        }
    }
    else {
        job->conn->SendAll(job->data, job->size);
    }
}

TEST(Net_Echo) {
    TcpListener l;
    TcpConnection client;
    TcpConnection server;
    ASSERT_TRUE(MakePair(l, client, server));
    client.SetNoDelay();
    server.SetNoDelay();

    uint8_t msg[5] = { 'h', 'e', 'l', 'l', 'o' };
    ASSERT_EQ(client.SendAll(msg, 5), NET_OK);
    uint8_t got[5];
    ASSERT_EQ(server.RecvAll(got, 5, 1000), NET_OK);
    ASSERT_EQ(server.SendAll(got, 5), NET_OK);   // server vraca isto
    uint8_t back[5];
    ASSERT_EQ(client.RecvAll(back, 5, 1000), NET_OK);
    for (int i = 0; i < 5; i++) ASSERT_EQ(back[i], msg[i]);
}

TEST(Net_OneMegabyte) {
    TcpListener l;
    TcpConnection client;
    TcpConnection server;
    ASSERT_TRUE(MakePair(l, client, server));

    uint32_t size = 1024 * 1024;
    uint8_t* data = new uint8_t[size];
    uint8_t* got = new uint8_t[size];
    for (uint32_t i = 0; i < size; i++) data[i] = (uint8_t)(i * 7);

    // salje druga nit, jer bi SendAll od 1 MB mogao da se zaglavi dok niko ne cita
    SendJob job;
    job.conn = &server;
    job.data = data;
    job.size = size;
    job.oneByte = false;
    Thread t;
    ASSERT_TRUE(t.Start(SenderThread, &job));

    NetResult r = client.RecvAll(got, size, 5000);
    bool joined = t.Join(5000);
    bool same = true;
    for (uint32_t i = 0; i < size; i++) {
        if (got[i] != data[i]) same = false;
    }
    delete[] data;
    delete[] got;
    ASSERT_EQ(r, NET_OK);
    ASSERT_TRUE(joined);
    ASSERT_TRUE(same);
}

TEST(Net_ByteByByte) {
    TcpListener l;
    TcpConnection client;
    TcpConnection server;
    ASSERT_TRUE(MakePair(l, client, server));
    server.SetNoDelay();

    uint8_t data[200];
    for (int i = 0; i < 200; i++) data[i] = (uint8_t)i;
    SendJob job;
    job.conn = &server;
    job.data = data;
    job.size = 200;
    job.oneByte = true;
    Thread t;
    ASSERT_TRUE(t.Start(SenderThread, &job));

    uint8_t got[200];
    NetResult r = client.RecvAll(got, 200, 5000);  // jedan poziv vraca svih 200
    ASSERT_TRUE(t.Join(5000));
    ASSERT_EQ(r, NET_OK);
    for (int i = 0; i < 200; i++) ASSERT_EQ(got[i], data[i]);
}

TEST(Net_RecvTimeout) {
    TcpListener l;
    TcpConnection client;
    TcpConnection server;
    ASSERT_TRUE(MakePair(l, client, server));

    uint8_t b[4];
    uint64_t t0 = NowMonoMs();
    ASSERT_EQ(client.RecvAll(b, 4, 100), NET_TIMEOUT);
    uint64_t ms = NowMonoMs() - t0;
    ASSERT_TRUE(ms >= 80);
    ASSERT_TRUE(ms < 1000);
}

TEST(Net_AcceptTimeout) {
    TcpListener l;
    ASSERT_EQ(l.Listen(0), NET_OK);
    TcpConnection c;
    uint64_t t0 = NowMonoMs();
    ASSERT_EQ(l.Accept(&c, 100), NET_TIMEOUT);
    ASSERT_TRUE(NowMonoMs() - t0 >= 80);
    ASSERT_TRUE(!c.IsOpen());
}

TEST(Net_ConnectRefused) {
    // uzmemo slobodan port pa zatvorimo listener: na tom portu niko ne slusa
    TcpListener l;
    ASSERT_EQ(l.Listen(0), NET_OK);
    uint16_t port = l.Port();
    l.Close();

    TcpConnection c;
    uint64_t t0 = NowMonoMs();
    NetResult r = c.Connect("127.0.0.1", port, 5000);
    uint64_t ms = NowMonoMs() - t0;
    ASSERT_EQ(r, NET_ERROR);   // odbijeno, a ne TIMEOUT
    ASSERT_TRUE(ms < 4500);    // Windows sam ponavlja pokusaj ~2 s, ali pre isteka
    ASSERT_TRUE(!c.IsOpen());
}

TEST(Net_PeerClosed) {
    TcpListener l;
    TcpConnection client;
    TcpConnection server;
    ASSERT_TRUE(MakePair(l, client, server));

    server.Close();  // druga strana zatvara vezu
    uint8_t b[4];
    ASSERT_EQ(client.RecvAll(b, 4, 1000), NET_CLOSED);
}

TEST(Net_WaitReadable) {
    TcpListener l;
    TcpConnection client;
    TcpConnection server;
    ASSERT_TRUE(MakePair(l, client, server));

    ASSERT_EQ(client.WaitReadable(50), NET_TIMEOUT);  // jos nista nije stiglo
    uint8_t x = 1;
    ASSERT_EQ(server.SendAll(&x, 1), NET_OK);
    ASSERT_EQ(client.WaitReadable(1000), NET_OK);
}

void RunNetTests() {
    RUN_TEST(Net_Echo);
    RUN_TEST(Net_OneMegabyte);
    RUN_TEST(Net_ByteByByte);
    RUN_TEST(Net_RecvTimeout);
    RUN_TEST(Net_AcceptTimeout);
    RUN_TEST(Net_ConnectRefused);
    RUN_TEST(Net_PeerClosed);
    RUN_TEST(Net_WaitReadable);
}