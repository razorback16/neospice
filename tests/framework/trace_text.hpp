#pragma once

#include <cmath>
#include <cstdlib>
#include <string>

namespace neospice::testing {

// The trace goldens are ngspice 47 records made with glibc. exp, log and pow
// of another C library may differ in the last digit, so only a glibc build can
// be held to the exact bits. Elsewhere a hexadecimal floating-point value may
// differ by this relative amount, or by kTraceValueFloor where two values near
// 1 cancel; all other text still has to be equal.
#ifdef __GLIBC__
inline constexpr double kTraceValueTolerance = 0.0;
#else
inline constexpr double kTraceValueTolerance = 1e-12;
#endif
inline constexpr double kTraceValueFloor = 1e-20;

// Compares two trace records written as compact JSON, where a floating-point
// value is a quoted hexadecimal string ("-0x1.8p-3").
inline bool trace_text_matches(const std::string& golden, const std::string& neo,
                               double tolerance = kTraceValueTolerance) {
    if (golden == neo) return true;
    if (tolerance == 0.0) return false;
    auto hex_float = [](const char* p) {
        if (*p == '-') ++p;
        return p[0] == '0' && p[1] == 'x';
    };
    const char* g = golden.c_str();
    const char* n = neo.c_str();
    while (*g != '\0' && *n != '\0') {
        if (*g != *n) return false;
        const bool quote = *g == '"';
        ++g;
        ++n;
        if (!quote || !hex_float(g) || !hex_float(n)) continue;
        char* g_end = nullptr;
        char* n_end = nullptr;
        const double a = std::strtod(g, &g_end);
        const double b = std::strtod(n, &n_end);
        if (!(a == b || std::abs(a - b) <= tolerance * std::abs(a) + kTraceValueFloor)) return false;
        g = g_end;
        n = n_end;
    }
    return *g == *n;
}

}  // namespace neospice::testing
