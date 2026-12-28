// SPDX-License-Identifier: GPL-2.0-or-later
// clang++ -std=c++20 -O3 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc tests/oracle/single_rounding.cpp
// Bit comparison with the original single rounding and multiplier helpers.
#include <local_step_math.h>
#include <cfenv>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace {
using namespace ppc;

[[gnu::noinline]] double reference_single(uint32_t fpscr, double x) {
    if (!(std::fabs(x) < 0x1p-126) || x == 0.0) return (double)(float)x;
    return tiny_single(fpscr,x);
}

[[gnu::noinline]] double reference_factor(uint64_t i) {
    if ((i & 0x7FF0000000000000ull) || !(i << 1))
        return std::bit_cast<double>((i & 0xFFFFFFFFF8000000ull) + (i & 0x8000000ull));
    return f25_subnormal(i);
}

unsigned checked;
void compare(uint64_t raw) {
    const auto x = std::bit_cast<double>(raw);
    if (bits(step_f25(x)) != bits(reference_factor(raw))) {
        std::fprintf(stderr,"factor mismatch %016llx\n",(unsigned long long)raw);
        std::exit(1);
    }
    Context c{};
    for (unsigned ni : {0u,unsigned(FPSCR_NI)}) {
        c.fpscr = ni;
        if (bits(step_fs(c,x)) != bits(reference_single(ni,x))) {
            std::fprintf(stderr,"single mismatch %016llx NI %u\n",(unsigned long long)raw,ni);
            std::exit(1);
        }
    }
    ++checked;
}
}

int main() {
    const int original = std::fegetround();
    for (int mode : {FE_TONEAREST,FE_DOWNWARD,FE_UPWARD,FE_TOWARDZERO}) {
        if (std::fesetround(mode) != 0) return 2;
        // Each sign and exponent, either side of a rounding carry, signed
        // zero, subnormals, overflow, infinities and both kinds of NaN.
        for (uint64_t head = 0; head < 4096; ++head)
            for (uint64_t frac : {0ull,1ull,0x7ffffffull,0x8000000ull,0x8000001ull,
                                  0xfffffffull,0x10000000ull,0x8000000000000ull,
                                  0xffffff7ffffffull,0xffffff8000000ull,0xfffffffffffffull})
                compare((head << 52) | frac);
        std::mt19937_64 random(613);
        for (int i=0; i<250000; ++i) compare(random());
    }
    if (std::fesetround(original) != 0) return 2;
    std::printf("PASS %u inputs, both NI settings, four rounding modes\n",checked);
}
