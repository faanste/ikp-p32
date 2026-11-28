#pragma once

/// @brief printf zasticen kriticnom sekcijom, da se linije iz vise niti ne mesaju.
/// Poziv sam ne dodaje novi red, pa ga pisati u fmt ("...\n").
void Log(const char* fmt, ...);