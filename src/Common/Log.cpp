#include "Common/Log.h"
#include "Common/Sync.h"
#include <stdarg.h>
#include <stdio.h>

static CriticalSection g_logCs;

void Log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    {
        ScopedLock lock(g_logCs);
        vprintf(fmt, args);
        fflush(stdout);
    }
    va_end(args);
}