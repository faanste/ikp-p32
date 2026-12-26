// winsock2.h mora pre svega ostalog
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "Net/TcpConnection.h"

#pragma comment(lib, "ws2_32.lib")

TcpConnection::TcpConnection() {
    sock = INVALID_SOCKET;
}

TcpConnection::~TcpConnection() {
    Close();
}

void TcpConnection::Attach(uintptr_t s) {
    Close();
    sock = s;
}

bool TcpConnection::IsOpen() {
    return sock != INVALID_SOCKET;
}

void TcpConnection::Close() {
    if (sock != INVALID_SOCKET) {
        closesocket((SOCKET)sock);
        sock = INVALID_SOCKET;
    }
}

void TcpConnection::Shutdown() {
    if (sock != INVALID_SOCKET) {
        shutdown((SOCKET)sock, SD_SEND);
    }
}

void TcpConnection::SetNoDelay() {
    BOOL on = TRUE;
    setsockopt((SOCKET)sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, (int)sizeof(on));
}

void TcpConnection::SetSendTimeout(uint32_t timeoutMs) {
    DWORD ms = timeoutMs;
    setsockopt((SOCKET)sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&ms, (int)sizeof(ms));
}

void TcpConnection::SetSendBuffer(uint32_t bytes) {
    int n = (int)bytes;
    setsockopt((SOCKET)sock, SOL_SOCKET, SO_SNDBUF, (const char*)&n, (int)sizeof(n));
}

NetResult TcpConnection::Connect(const char* host, uint16_t port, uint32_t timeoutMs) {
    Close();

    // adresa iz teksta ("127.0.0.1" ili ime racunara)
    addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    char portText[16];
    sprintf_s(portText, sizeof(portText), "%u", (unsigned)port);
    addrinfo* addr = NULL;
    if (getaddrinfo(host, portText, &hints, &addr) != 0) return NET_ERROR;

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        freeaddrinfo(addr);
        return NET_ERROR;
    }

    // neblokirajuci rezim, da connect ne bi cekao predugo
    u_long nonBlocking = 1;
    ioctlsocket(s, FIONBIO, &nonBlocking);

    int rc = connect(s, addr->ai_addr, (int)addr->ai_addrlen);
    freeaddrinfo(addr);
    if (rc == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK) {
        closesocket(s);
        return NET_ERROR;
    }

    if (rc == SOCKET_ERROR) {
        // cekamo da se veza uspostavi (writefds) ili da padne (exceptfds)
        fd_set wset;
        fd_set eset;
        FD_ZERO(&wset);
        FD_ZERO(&eset);
        FD_SET(s, &wset);
        FD_SET(s, &eset);
        timeval tv;
        tv.tv_sec = (long)(timeoutMs / 1000);
        tv.tv_usec = (long)((timeoutMs % 1000) * 1000);
        int n = select(0, NULL, &wset, &eset, &tv);
        if (n == 0) {
            closesocket(s);
            return NET_TIMEOUT;
        }
        if (n == SOCKET_ERROR || FD_ISSET(s, &eset)) {
            closesocket(s);  // npr. port je zatvoren
            return NET_ERROR;
        }
        // jos jedna provera: da li je connect zavrsio bez greske
        int err = 0;
        int errLen = (int)sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &errLen);
        if (err != 0) {
            closesocket(s);
            return NET_ERROR;
        }
    }

    // nazad u blokirajuci rezim; timeout-e za citanje radimo preko select
    u_long blocking = 0;
    ioctlsocket(s, FIONBIO, &blocking);
    sock = (uintptr_t)s;
    return NET_OK;
}

NetResult TcpConnection::SendAll(const uint8_t* data, uint32_t n) {
    if (sock == INVALID_SOCKET) return NET_ERROR;
    uint32_t sent = 0;
    while (sent < n) {
        int rc = send((SOCKET)sock, (const char*)data + sent, (int)(n - sent), 0);
        if (rc == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAECONNRESET || err == WSAECONNABORTED) return NET_CLOSED;
            if (err == WSAETIMEDOUT) return NET_TIMEOUT;  // ako je postavljen SO_SNDTIMEO
            return NET_ERROR;
        }
        sent += (uint32_t)rc;
    }
    return NET_OK;
}

NetResult TcpConnection::WaitReadable(uint32_t timeoutMs) {
    if (sock == INVALID_SOCKET) return NET_ERROR;
    fd_set rset;
    FD_ZERO(&rset);
    FD_SET((SOCKET)sock, &rset);
    timeval tv;
    tv.tv_sec = (long)(timeoutMs / 1000);
    tv.tv_usec = (long)((timeoutMs % 1000) * 1000);
    int n = select(0, &rset, NULL, NULL, &tv);
    if (n == 0) return NET_TIMEOUT;
    if (n == SOCKET_ERROR) return NET_ERROR;
    return NET_OK;
}

NetResult TcpConnection::RecvAll(uint8_t* buf, uint32_t n, uint32_t timeoutMs) {
    if (sock == INVALID_SOCKET) return NET_ERROR;
    uint64_t deadline = GetTickCount64() + timeoutMs;
    uint32_t got = 0;
    while (got < n) {
        // koliko jos smemo da cekamo
        uint64_t now = GetTickCount64();
        uint32_t left = 0;
        if (now < deadline) left = (uint32_t)(deadline - now);

        NetResult w = WaitReadable(left);
        if (w != NET_OK) return w;

        int rc = recv((SOCKET)sock, (char*)buf + got, (int)(n - got), 0);
        if (rc == 0) return NET_CLOSED;  // druga strana zatvorila vezu
        if (rc == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAECONNRESET || err == WSAECONNABORTED) return NET_CLOSED;
            return NET_ERROR;
        }
        got += (uint32_t)rc;
    }
    return NET_OK;
}