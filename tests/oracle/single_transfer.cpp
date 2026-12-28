// SPDX-License-Identifier: GPL-2.0-or-later
// Compare transfer bits against the unmodified helpers. See tests/rollback/PROFILING.md.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <bit>
#include "local_step_math.h"
#include "local_single_transfer.h"

[[gnu::noinline]] uint64_t load_new(uint32_t v) {
    return ppc::bits(ppc::from_single(v));
}
[[gnu::noinline]] uint32_t store_new(uint64_t x, bool flush) {
    return ppc::to_single(std::bit_cast<double>(x), flush);
}
[[gnu::noinline]] uint32_t store_default(uint64_t x) {
    return ppc::to_single(std::bit_cast<double>(x));
}
#undef from_single
#undef to_single

static unsigned singles, doubles;
void check32(uint32_t v) {
    ++singles;
    if (load_new(v) != ppc::bits(ppc::from_single(v))) {
        std::fprintf(stderr, "load mismatch %08X\n", v);
        std::exit(1);
    }
}
void check64(uint64_t x) {
    ++doubles;
    const double d = std::bit_cast<double>(x);
    if (store_new(x, true) != ppc::to_single(d, true)
        || store_new(x, false) != ppc::to_single(d, false)
        || store_default(x) != ppc::to_single(d)) {
        std::fprintf(stderr, "store mismatch %016llX\n", (unsigned long long)x);
        std::exit(1);
    }
}
int main() {
    // Both signs and every exponent, including zeros, min/max subnormal,
    // the 874 and 897 boundaries, infinities, signaling and quiet NaNs.
    constexpr uint32_t f32[] = {0, 1, 0x7fffff};
    constexpr uint64_t f64[] = {0, 1, 0xfffffffffffffull};
    for (uint32_t se=0; se<512; ++se)
        for (auto mant : f32) check32((se << 23) | mant);
    for (uint64_t se=0; se<4096; ++se)
        for (auto mant : f64) check64((se << 52) | mant);
    uint64_t seed=0x352de4bad1f609a7ull;
    for (unsigned i=0; i<262144; ++i) {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        check32(uint32_t(seed));
        check64(seed);
    }
    std::printf("single=%u double=%u flush=both gameplay_accepted=0\n",singles,doubles);
}
