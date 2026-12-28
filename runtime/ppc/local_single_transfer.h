// SPDX-License-Identifier: GPL-2.0-or-later
// Local CPU comparison only. Force-include in the selected units.
#pragma once
#ifndef S4_LOCAL_STEP_MATH
#error Requires the exact factor baseline
#endif
#include "local_step_math.h"
namespace ppc {
S4_HOT double local_from_single(uint32_t v) {
    // lfs_rare already performs this identical cast for subnormals.
    if (S4_LIKELY((v << 1) < 0xff000000u)) return (double)std::bit_cast<float>(v);
    return lfs_rare(v);  // Inf and NaN, including signaling payloads
}
S4_HOT uint32_t local_to_single(double d, bool flush = false) {
    const uint64_t x = bits(d);
    // Accept signed zeros and exponent >= 897. Preserve the original bit extraction.
    if (S4_LIKELY(!tiny_nonzero(x, 0x1p-126)))
        return ((uint32_t)(x >> 32) & 0xC0000000u) | ((uint32_t)(x >> 29) & 0x3FFFFFFFu);
    return stfs_rare(x, flush);
}
}
#define from_single(...) local_from_single(__VA_ARGS__)
#define to_single(...) local_to_single(__VA_ARGS__)
