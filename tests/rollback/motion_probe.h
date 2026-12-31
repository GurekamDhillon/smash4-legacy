// SPDX-License-Identifier: GPL-3.0-or-later
// US v304, two human seats. Bounded, read-only sampling for offline trials.
// The caller must check the expected kind to avoid crediting the wrong fighter.
#pragma once
#include "../../runtime/driver/landing_reader.h"
#include "../../runtime/driver/script.h"
#include "ppc.h"
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <string_view>
namespace {
using namespace driver;
using U = uint32_t;
using W = uint64_t;
void need(bool ok, const char *why) {
    if (!ok) {
        std::fprintf(stderr, "failed %s at %llu\n", why, (unsigned long long)frame());
        std::exit(3);
    }
}
U word(W addr) {
    need(addr >= 0x10000000 && addr <= W(ppc::RAM_SIZE) - 4 && !(addr & 3), "word bounds");
    const auto *b = ppc::span(U(addr), 4, false);
    need(b != nullptr, "word map");
    return U(b[0]) << 24 | U(b[1]) << 16 | U(b[2]) << 8 | b[3];
}
U real(W addr) {
    const U value = word(addr);
    need((value & 0x7f800000) != 0x7f800000, "nonfinite sample");
    return value;
}
struct Body {
    landing::Actor a{};
    U x{}, y{}, z{}, gate{}, mask{};
    std::array<U, 16> slots{};
    bool operator==(const Body &) const = default;
};
Body read(const landing::Actor &a, U seat) {
    need(a.entry == seat && a.kind < 58, "fixture fighters");
    const W entry = word(W(word(0x102f7024)) + 36 + 4 * seat);
    const W block = word(entry + 0xdc0), owner = word(block + 12);
    need(word(block) == a.handle && word(block + 4) == a.kind && word(block + 8) == seat &&
             owner == block + 560 && word(owner) == a.handle,
         "accessor changed");
    const W posture = word(owner + 0x18), kinetic = word(owner + 0x34);
    need(posture == word(owner + 0x72e4) && word(posture) == 0x10129264 && word(posture + 0x78) == owner,
         "posture owner");
    need(kinetic == word(owner + 0x7278) && word(kinetic) == 0x1012c5c0 && word(kinetic + 4) == owner &&
             word(kinetic + 12) == 8 && word(kinetic + 16) == kinetic + 24,
         "kinetic owner");
    Body b{};
    b.a = a;
    b.x = real(posture + 16);
    b.y = real(posture + 20);
    b.z = real(posture + 24);
    b.gate = word(kinetic + 0x120) >> 24;
    if (b.gate)
        return b;
    constexpr U offsets[]{0x2c0, 0x334, 0x370, 0x3d8, 0x430, 0x488, 0x4e0, 0x514};
    for (U i = 0; i < 8; i++) {
        const W row = kinetic + 24 + 16 * i, source = word(row);
        need(source == kinetic + offsets[i] && word(row + 4) == i, "energy table");
        if (!(word(source + 24) >> 24))
            continue;
        b.mask |= 1u << i;
        b.slots[2 * i] = real(source);
        b.slots[2 * i + 1] = real(source + 4);
    }
    return b;
}
struct Event {
    Hashes h{};
    U pictures{};
    Body fighters[2]{};
    bool operator==(const Event &) const = default;
};
Event sample() {
    const auto a = landing::observe([](U addr) -> std::optional<U> { return word(addr); }, ppc::RAM_SIZE);
    need(a.has_value(), "actor registry");
    return {hashes(), pictures(), {read((*a)[0], 0), read((*a)[1], 1)}};
}
void emit(U p, const Hashes &h) {
    std::printf(" %u %016llX %016llX %016llX %016llX", p, (unsigned long long)h.memory,
                (unsigned long long)h.threads, (unsigned long long)h.drawn, (unsigned long long)h.heard);
}
void report(U pass, U branch, int tick, const Event &e) {
    std::printf("obs %u %u %d", pass, branch, tick);
    emit(e.pictures, e.h);
    for (const auto &b : e.fighters) {
        const auto &a = b.a;
        for (U x : {a.entry, a.handle, a.kind, a.status, a.motion, a.clock, a.previous, a.offset, a.rate, b.x,
                    b.y, b.z, b.gate, b.mask})
            std::printf(" %08X", x);
        for (U x : b.slots)
            std::printf(" %08X", x);
    }
    std::puts("");
}
} // namespace
