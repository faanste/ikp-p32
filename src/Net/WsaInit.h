#pragma once

// Pokrece Winsock. Napravi se jedan objekat na pocetku main-a,
// a kad main zavrsi, destruktor pozove WSACleanup.
class WsaInit {
public:
    WsaInit();
    ~WsaInit();
    bool Ok();  // da li je WSAStartup uspeo

private:
    bool ok;
};