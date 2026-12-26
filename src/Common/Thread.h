#pragma once
#include "Common/Platform.h"

typedef void (*ThreadFn)(void* arg);

// Nit preko _beginthreadex. Pre destruktora obavezno pozvati Join.
class Thread {
public:
    Thread();
    ~Thread();
    // Pokrece nit. Vraca false ako je vec pokrenuta ili pokretanje nije uspelo.
    bool Start(ThreadFn fn, void* arg);
    // Ceka kraj niti. Vraca true ako je nit zavrsena (ili nikad nije pokrenuta).
    bool Join(uint32_t timeoutMs);
private:
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;
    static unsigned __stdcall Entry(void* self);
    HANDLE m_handle;
    ThreadFn m_fn;
    void* m_arg;
};
