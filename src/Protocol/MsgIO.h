#pragma once
// Ime nije SendMessage jer windows.h vec ima makro sa tim imenom.
#include <stdint.h>
#include "Net/TcpConnection.h"
#include "Protocol/Messages.h"

// Salje zaglavlje pa payload. h.length se ovde postavlja na payloadLen.
NetResult SendMsg(TcpConnection& conn, MsgHeader h, const uint8_t* payload, uint32_t payloadLen);

// Prima jednu poruku: prvo 12 B zaglavlja, proveri ga, pa payload u buf.
// Za zaglavlje i za payload ceka najvise po timeoutMs.
// NET_BAD_MSG: nepoznat type, length > MAX_PAYLOAD ili payload ne staje u buf.
// Posle NET_BAD_MSG vezu treba zatvoriti.
NetResult RecvMsg(TcpConnection& conn, MsgHeader* h, uint8_t* buf, uint32_t cap, uint32_t timeoutMs);