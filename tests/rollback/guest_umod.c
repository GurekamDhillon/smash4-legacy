// SPDX-License-Identifier: GPL-3.0-or-later
// The guest calendar test needs one compiler helper normally provided by
// the PowerPC libgcc archive. The freestanding Windows test links without it.
typedef unsigned long long u64;
u64 __umoddi3(u64 value, u64 divisor) {
    u64 rem = 0;
    for (unsigned i = 0; i < 64; ++i) {
        const unsigned carry = (unsigned)(rem >> 63);
        rem = (rem << 1) | (value >> 63);
        value <<= 1;
        if (carry || rem >= divisor) rem -= divisor;
    }
    return rem;
}
