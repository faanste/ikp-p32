#include <winsock2.h>
#include <ws2tcpip.h>
#include <string.h>
#include "Net/TcpListener.h"

#pragma comment(lib, "ws2_32.lib")

TcpListener::TcpListener() {
    sock = INVALID_SOCKET;
}

TcpListener::~TcpListener() {
    Close();
}

void TcpListener::Close() {
    if (sock != INVALID_SOCKET) {
        closesocket((SOCKET)sock);
        sock = INVALID_SOCKET;
    }
}

NetResult TcpListener::Listen(uint16_t port) {
    Close();
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return NET_ERROR;

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);  // sve mrezne kartice
    addr.sin_port = htons(port);

    if (bind(s, (sockaddr*)&addr, (int)sizeof(addr)) == SOCKET_ERROR) {
        closesocket(s);
        return NET_ERROR;
    }
    if (listen(s, SOMAXCONN) == SOCKET_ERROR) {
        closesocket(s);
        return NET_ERROR;
    }
    sock = (uintptr_t)s;
    return NET_OK;
}

NetResult TcpListener::Accept(TcpConnection* conn, uint32_t timeoutMs) {
    if (sock == INVALID_SOCKET) return NET_ERROR;

    // select ceka da neko pokusa da se poveze
    fd_set rset;
    FD_ZERO(&rset);
    FD_SET((SOCKET)sock, &rset);
    timeval tv;
    tv.tv_sec = (long)(timeoutMs / 1000);
    tv.tv_usec = (long)((timeoutMs % 1000) * 1000);
    int n = select(0, &rset, NULL, NULL, &tv);
    if (n == 0) return NET_TIMEOUT;
    if (n == SOCKET_ERROR) return NET_ERROR;

    SOCKET c = accept((SOCKET)sock, NULL, NULL);
    if (c == INVALID_SOCKET) return NET_ERROR;
    conn->Attach((uintptr_t)c);
    return NET_OK;
}

uint16_t TcpListener::Port() {
    sockaddr_in addr;
    int len = (int)sizeof(addr);
    if (getsockname((SOCKET)sock, (sockaddr*)&addr, &len) == SOCKET_ERROR) return 0;
    return ntohs(addr.sin_port);
}