#include "Common/Sync.h"

CriticalSection::CriticalSection() { InitializeCriticalSection(&m_cs); }
CriticalSection::~CriticalSection() { DeleteCriticalSection(&m_cs); }
void CriticalSection::Enter() { EnterCriticalSection(&m_cs); }
void CriticalSection::Leave() { LeaveCriticalSection(&m_cs); }

ScopedLock::ScopedLock(CriticalSection& cs) : m_cs(cs) { m_cs.Enter(); }
ScopedLock::~ScopedLock() { m_cs.Leave(); }

Event::Event() : m_h(CreateEventW(NULL, TRUE, FALSE, NULL)) {}
Event::~Event() { if (m_h) CloseHandle(m_h); }
void Event::Set() { SetEvent(m_h); }
void Event::Reset() { ResetEvent(m_h); }
bool Event::Wait(uint32_t timeoutMs) { return WaitForSingleObject(m_h, timeoutMs) == WAIT_OBJECT_0; }
HANDLE Event::Handle() const { return m_h; }

Semaphore::Semaphore(uint32_t initial) : m_h(CreateSemaphoreW(NULL, (LONG)initial, 0x7FFFFFFF, NULL)) {}
Semaphore::~Semaphore() { if (m_h) CloseHandle(m_h); }
void Semaphore::Release(uint32_t n) { ReleaseSemaphore(m_h, (LONG)n, NULL); }
bool Semaphore::Wait(uint32_t timeoutMs) { return WaitForSingleObject(m_h, timeoutMs) == WAIT_OBJECT_0; }
HANDLE Semaphore::Handle() const { return m_h; }