#pragma once
#include "Common/Platform.h"

// Boje za LogColor
const WORD LOG_WHITE  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
const WORD LOG_GRAY   = FOREGROUND_INTENSITY;                                         // nema podataka (COMM_LOST)
const WORD LOG_GREEN  = FOREGROUND_GREEN | FOREGROUND_INTENSITY;                      // u redu, ONLINE
const WORD LOG_YELLOW = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;     // upozorenje
const WORD LOG_RED    = FOREGROUND_RED | FOREGROUND_INTENSITY;                        // greska, OFFLINE
const WORD LOG_CYAN   = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;    // naslovi i digitalne tacke

// printf zasticen kriticnom sekcijom, da se linije iz vise niti ne mesaju.
// Ne dodaje novi red, pa se "\n" pise u fmt.
void Log(const char* fmt, ...);

// Isto kao Log, ali u boji. Ako izlaz ide u fajl, ispisuje obican tekst.
void LogColor(WORD color, const char* fmt, ...);
