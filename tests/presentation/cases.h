// SPDX-License-Identifier: GPL-3.0-or-later
// Named cases with their counts, for every test in this folder.
#pragma once
#include <cstddef>
#include <cstdio>

inline unsigned checks, failures;
inline void check(bool ok, const char* what, int line) {
    ++checks;
    if (ok) return;
    ++failures;
    std::fprintf(stderr, "line %d failed %s\n", line, what);
}
#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__, __LINE__)

struct Case { const char* name; void (*run)(); };
// Gives the exit code of the program.
template<std::size_t N> int run_cases(const char* what, const Case (&cases)[N]) {
    int failed = 0;
    for (const auto& c : cases) {
        const unsigned checks_before = checks, failures_before = failures;
        c.run();
        const bool ok = failures == failures_before;
        failed += !ok;
        std::printf("%s %s, %u checks\n", ok ? "PASS" : "FAIL", c.name, checks - checks_before);
    }
    std::printf("%d of %d %s cases passed, %u checks, %u failures\n", int(N) - failed, int(N), what, checks, failures);
    return failed ? 1 : 0;
}
