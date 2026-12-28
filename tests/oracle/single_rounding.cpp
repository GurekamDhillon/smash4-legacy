// SPDX-License-Identifier: GPL-2.0-or-later
// clang++ -std=c++20 -O3 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc tests/oracle/single_rounding.cpp
// Bit comparison with the original single rounding and multiplier helpers.
#include <local_step_math.h>
// Compare with the unmodified helpers even when the local option was passed.
#undef madds
#undef msubs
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
    const auto factor = bits(reference_factor(raw));
    if (bits(step_f25(x)) != factor || bits(step_factor(x)) != factor) {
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

void mac(double a, double factor, double b) {
    if (bits(step_mac<false>(a,factor,b)) != bits(madds(a,factor,b)) ||
        bits(step_mac<true>(a,factor,b)) != bits(msubs(a,factor,b))) {
        std::fprintf(stderr,"multiply-add mismatch %016llx %016llx %016llx\n",
                     (unsigned long long)bits(a), (unsigned long long)bits(factor),
                     (unsigned long long)bits(b));
        std::exit(1);
    }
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
        for (int i=0; i<25000; ++i) {
            const double a = std::bit_cast<double>(random());
            const double b = std::bit_cast<double>(random());
            const auto x = random();
            mac(a,from_single(uint32_t(x)),b);
            mac(a,std::bit_cast<double>(x),b);
            mac(a,std::bit_cast<double>(x & 0xfffffffff0000000ull),b);
        }
        // Exact halfway values must still pass through the tie correction.
        for (double x : {1.0, -1.0, 0.0, -0.0})
            mac(1.0,x,0x1p-24);
        mac(from_single(0x7f800001),from_single(0xff800042),from_single(0x7fc00007));
    }
    if (std::fesetround(original) != 0) return 2;
    std::printf("PASS %u inputs, both NI settings, four rounding modes\n",checked);
}
