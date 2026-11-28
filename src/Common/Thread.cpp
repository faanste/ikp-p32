#include "Common/Thread.h"
#include <process.h>

Thread::Thread() : m_handle(NULL), m_fn(NULL), m_arg(NULL) {}

Thread::~Thread() { if (m_handle) CloseHandle(m_handle); }

unsigned __stdcall Thread::Entry(void* self) {
    Thread* t = static_cast<Thread*>(self);
    t->m_fn(t->m_arg);
    return 0;
}

bool Thread::Start(ThreadFn fn, void* arg) {
    if (m_handle != NULL || fn == NULL) return false;
    m_fn = fn;
    m_arg = arg;
    uintptr_t h = _beginthreadex(NULL, 0, &Thread::Entry, this, 0, NULL);
    if (h == 0) return false;
    m_handle = reinterpret_cast<HANDLE>(h);
    return true;
}

bool Thread::Join(uint32_t timeoutMs) {
    if (m_handle == NULL) return true;
    return WaitForSingleObject(m_handle, timeoutMs) == WAIT_OBJECT_0;
}