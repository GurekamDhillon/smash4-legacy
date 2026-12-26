// SPDX-License-Identifier: GPL-3.0-or-later
// Version 1 for S4. A session must agree on this schema before starting.
// This is incompatible with a Melee session despite the identical byte count.
#pragma once
#include <array>
#include <cstdint>

namespace host::pad_wire {
constexpr uint32_t buttons_mask = (1u << 17) - 1;
constexpr unsigned size = 8;
using Bytes = std::array<uint8_t, size>;

// Mixed-radix digits keep all four kinds, all 17 buttons and the full script
// precision in eight bytes. Signed stick digits map 0,-1,+1,-2,+2,... to 0..200.
// Thus 8 zero bytes always mean unplugged. Bit 63 is reserved for future use.
struct Values {
    uint32_t kind = 0, buttons = 0;
    int axes[4] = {};
    int triggers[2] = {};
    bool operator==(const Values&) const = default;
};
constexpr uint64_t range = (1ULL << 19) * 201 * 201 * 201 * 201 * 101 * 101;
static_assert(range < (1ULL << 63));

inline bool encode(const Values& pad, Bytes& out) {
    if (pad.kind > 3 || pad.buttons > buttons_mask) return false;
    uint64_t value = (pad.kind << 17) | pad.buttons;
    for (int x : pad.axes) {
        if (x < -100 || x > 100) return false;
        value = value * 201 + (x < 0 ? -2 * x - 1 : 2 * x);
    }
    for (int x : pad.triggers) {
        if (x < 0 || x > 100) return false;
        value = value * 101 + x;
    }
    for (unsigned i = 0; i < size; ++i) out[i] = uint8_t(value >> (8 * i));
    return true;
}

inline uint64_t number(const uint8_t* bytes) {
    uint64_t value = 0;
    for (unsigned i = 0; i < size; ++i) value |= uint64_t(bytes[i]) << (8 * i);
    return value;
}
inline bool valid(const uint8_t* bytes) { return number(bytes) < range; }

inline bool decode(const uint8_t* bytes, Values& pad) {
    uint64_t value = number(bytes);
    if (value >= range) return false;
    for (int i = 1; i >= 0; --i) {
        pad.triggers[i] = int(value % 101);
        value /= 101;
    }
    for (int i = 3; i >= 0; --i) {
        int digit = int(value % 201);
        pad.axes[i] = digit % 2 ? -(digit + 1) / 2 : digit / 2;
        value /= 201;
    }
    pad.buttons = uint32_t(value) & buttons_mask;
    pad.kind = uint32_t(value >> 17);
    return true;
}
} // namespace host::pad_wire
