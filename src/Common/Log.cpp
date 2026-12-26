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

void LogColor(WORD color, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    {
        ScopedLock lock(g_logCs);
        fflush(stdout);   // ono sto je ranije ispisano ostaje u staroj boji

        // Uspeva samo ako je izlaz konzola, a ne fajl
        HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
        CONSOLE_SCREEN_BUFFER_INFO info;
        bool isConsole = GetConsoleScreenBufferInfo(console, &info) != 0;

        // Menja se samo boja slova (donja 4 bita), pozadina ostaje ista
        if (isConsole) SetConsoleTextAttribute(console, (WORD)((info.wAttributes & 0xFFF0) | color));
        vprintf(fmt, args);
        fflush(stdout);
        if (isConsole) SetConsoleTextAttribute(console, info.wAttributes);
    }
    va_end(args);
}
