#pragma once
#pragma once
#include "Common/EventRecord.h"

// Kruzni bafer dogadjaja (prvi upisan = prvi procitan).
// Na RTU-u imamo dva: ring (neposlati) i inflight (poslati, cekaju ACK).
// Nema svoj lokot, stiti ga kriticna sekcija RTU-a.
class EventRing {
public:
    EventRing(uint32_t capacity);
    ~EventRing();

    // Dodaje na kraj. Ako je pun, gazi najstariji i vraca true.
    bool Push(EventRecord e);

    // Prebacuje najstarije u dst (najvise max, i koliko dst ima mesta). Vraca koliko je prebaceno.
    uint32_t MoveTo(EventRing& dst, uint32_t max);

    // Kopira najvise max najstarijih u niz out, ne brise ih. Vraca koliko je kopirano.
    uint32_t CopyTo(EventRecord* out, uint32_t max);

    // Brise sa pocetka sve sa seq <= seq. Vraca koliko je obrisano.
    uint32_t AckUpTo(uint32_t seq);

    // Brise sve. Vraca koliko ih je bilo.
    uint32_t Clear();

    uint32_t Count();     // koliko ih ima
    uint32_t Capacity();  // velicina bafera
    uint32_t Free();      // koliko ima slobodnih mesta
    bool IsEmpty();
    bool IsFull();

private:
    EventRecord* items;  // niz dogadjaja
    uint32_t capacity;   // velicina niza
    uint32_t head;       // indeks najstarijeg
    uint32_t count;      // koliko ih trenutno ima
};