#include "Common/Time.h"

uint64_t NowMonoMs() { return GetTickCount64(); }

uint64_t NowUnixMs() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    // FILETIME je u jedinicama od 100 ns od 1601; 116444736000000000 je pomeraj do 1970.
    return (u.QuadPart - 116444736000000000ULL) / 10000ULL;
}