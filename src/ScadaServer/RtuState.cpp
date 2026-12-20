#include "RtuState.h"
#include <string.h>

RtuState::RtuState(uint16_t rtuId, uint16_t rtuPort, uint32_t analog, uint32_t digital) {
    id = rtuId;
    port = rtuPort;
    analogCount = analog;
    pointCount = analog + digital;
    msgSeq = 0;

    points = new MasterPoint[pointCount];
    for (uint32_t i = 0; i < pointCount; ++i) {
        points[i].value = 0.0f;
        points[i].type = i < analog ? 0 : 1;   // prvo analogne, pa digitalne (kao na RTU-u)
        points[i].quality = QUALITY_COMM_LOST; // na startu nista ne znamo
        points[i].dirty = true;
        points[i].timeMs = 0;
    }

    lastSeq = 0;
    online = false;
    busy = false;
    integrityDue = false;
    nextEventMs = 0;
    nextIntegrityMs = 0;
    reconnectAtMs = 0;
    backoffMs = 1000;
    ovfAtMs = 0;

    memset(&c, 0, sizeof(c));
    latSumIntervalMs = 0;
    latCountInterval = 0;
    latMaxIntervalMs = 0;
}

RtuState::~RtuState() {
    conn.Close();
    delete[] points;
}

void RtuState::MarkCommLostLocked() {
    for (uint32_t i = 0; i < pointCount; ++i) {
        points[i].quality = QUALITY_COMM_LOST;
        points[i].dirty = true;
    }
}