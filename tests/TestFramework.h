#pragma once
#include <stdio.h>
#include "Common/Log.h"

// Minimalni okvir za testove. Svaki test je funkcija TEST(ime), main vraca broj palih testova.
namespace tf {
    inline int& AssertFails() { static int n = 0; return n; }  // padovi u trenutnom testu
    inline int& FailedTests() { static int n = 0; return n; }  // broj palih testova
}

#define TEST(name) static void name()

#define ASSERT_TRUE(cond) \
    do { if (!(cond)) { \
        LogColor(LOG_RED, "  ASSERT_TRUE fail %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        tf::AssertFails()++; return; } } while (0)

#define ASSERT_EQ(a, b) \
    do { long long _a = static_cast<long long>(a); long long _b = static_cast<long long>(b); \
        if (_a != _b) { \
        LogColor(LOG_RED, "  ASSERT_EQ fail %s:%d: %s (%lld) != %s (%lld)\n", \
               __FILE__, __LINE__, #a, _a, #b, _b); \
        tf::AssertFails()++; return; } } while (0)

#define RUN_TEST(name) \
    do { tf::AssertFails() = 0; name(); \
        if (tf::AssertFails() != 0) { LogColor(LOG_RED, "[FAIL] %s\n", #name); tf::FailedTests()++; } \
        else { LogColor(LOG_GREEN, "[ OK ] %s\n", #name); } } while (0)
