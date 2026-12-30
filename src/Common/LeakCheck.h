#pragma once
#include <crtdbg.h>

// Ukljucuje proveru curenja memorije na kraju programa (samo Debug).
// Izvestaj ide i u Output prozor i na stderr, pa ga vide i skripte.
inline void EnableLeakCheck() {
#ifdef _DEBUG
    _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_LEAK_CHECK_DF);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_DEBUG | _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
#endif
}