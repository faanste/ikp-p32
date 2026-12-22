#pragma once
#include <stdint.h>

// Rezultat svake mrezne operacije
enum NetResult {
    NET_OK,       // uspelo
    NET_TIMEOUT,  // isteklo vreme
    NET_CLOSED,   // druga strana zatvorila vezu
    NET_ERROR,    // greska soketa
    NET_BAD_MSG   // stigla neispravna poruka (koristi Protocol/MsgIO)
};

// Jedna TCP veza. Soket cuvamo kao broj da ovde ne bismo ukljucivali winsock2.h
// (inace bi se svadjao sa windows.h u fajlovima koji ovo ukljuce).
// Objekat se ne kopira, prosledjuje se preko reference ili pokazivaca.
class TcpConnection {
public:
    TcpConnection();
    ~TcpConnection();  // zatvara soket ako je otvoren

    // Povezuje se na host:port, ceka najvise timeoutMs.
    NetResult Connect(const char* host, uint16_t port, uint32_t timeoutMs);

    // Salje svih n bajtova (send ume da posalje manje, pa se vrti u petlji).
    NetResult SendAll(const uint8_t* data, uint32_t n);

    // Prima tacno n bajtova, ukupno ceka najvise timeoutMs.
    NetResult RecvAll(uint8_t* buf, uint32_t n, uint32_t timeoutMs);

    // Ceka da stigne nesto za citanje (NET_OK) ili da istekne vreme (NET_TIMEOUT).
    NetResult WaitReadable(uint32_t timeoutMs);

    void SetNoDelay();  // iskljucuje Nagle, male poruke idu odmah
    void SetSendTimeout(uint32_t timeoutMs);  // send ceka najvise ovoliko (SO_SNDTIMEO)
    void SetSendBuffer(uint32_t bytes);       // velicina bafera za slanje (SO_SNDBUF)
    void Shutdown();    // javlja drugoj strani da vise ne saljemo
    void Close();       // zatvara soket
    bool IsOpen();

    // TcpListener ovim predaje prihvaceni soket
    void Attach(uintptr_t s);

private:
    uintptr_t sock;  // SOCKET
};