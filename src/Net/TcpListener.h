#pragma once
#include <stdint.h>
#include "Net/TcpConnection.h"

// Soket koji ceka nove veze na jednom portu (RTU server, prijava operatera).
class TcpListener {
public:
    TcpListener();
    ~TcpListener();  // zatvara soket

    // Pocinje da slusa na portu. Port 0 = sistem bira slobodan port (za testove).
    NetResult Listen(uint16_t port);

    // Ceka novu vezu najvise timeoutMs. Kad stigne, predaje je u conn.
    NetResult Accept(TcpConnection* conn, uint32_t timeoutMs);

    uint16_t Port();  // na kom portu slusa
    void Close();

private:
    uintptr_t sock;  // SOCKET
};