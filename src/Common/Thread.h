#pragma once
#include "Common/Platform.h"

typedef void (*ThreadFn)(void* arg);

/// @brief Nit preko _beginthreadex. Pre destruktora obavezno pozvati Join.
class Thread {
public:
    Thread();
    ~Thread();
    /// @brief Pokrece nit. @return false ako je vec pokrenuta ili pokretanje nije uspelo.
    bool Start(ThreadFn fn, void* arg);
    /// @brief Ceka kraj niti. @return true ako je nit zavrsena (ili nikad nije pokrenuta).
    bool Join(uint32_t timeoutMs);
private:
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;
    static unsigned __stdcall Entry(void* self);
    HANDLE m_handle;
    ThreadFn m_fn;
    void* m_arg;
};
