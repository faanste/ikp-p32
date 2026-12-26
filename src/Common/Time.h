#pragma once
#include "Common/Platform.h"

// Monotono vreme u ms (za rokove i timeout-e). Ne ide unazad.
uint64_t NowMonoMs();
// Unix vreme u ms (za time_ms u dogadjaju).
uint64_t NowUnixMs();
