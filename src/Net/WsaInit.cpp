#include <winsock2.h>
#include "Net/WsaInit.h"

#pragma comment(lib, "ws2_32.lib")

WsaInit::WsaInit() {
    WSADATA data;
    ok = (WSAStartup(MAKEWORD(2, 2), &data) == 0);
}

WsaInit::~WsaInit() {
    if (ok) WSACleanup();
}

bool WsaInit::Ok() {
    return ok;
}