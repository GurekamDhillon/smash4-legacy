// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "slot_bank.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <span>

namespace ppc {
alignas(64) uint8_t g_dirty[PAGE_COUNT];
uint8_t* region(uint32_t, uint32_t, bool) { std::abort(); }
[[noreturn]] void fatal(Context&, const char*, uint32_t) { std::abort(); }
}

struct Pair {
    const char* id;
    sourceport::Op op;
    ppc::Fn baseline, port;
};

inline int compare(std::span<const Pair> pairs) {
    using sourceport::Op;
    constexpr uint32_t edge[] = {
        0, 1, 0xffffffffu, 0x80000000u, 0x7fffffff, 0x7fc00001, 0xff800000,
        0x7f800000, 0x007fffff, 0x00800000, 0x3f800000, 0xbf800000, 0x7f800001,
        0x7f7fffff, 0xff7fffff, 0x80000001
    };
    constexpr unsigned count = 2048;
    std::mt19937 rng(0x51d38);
    std::array<uint8_t, 16384> a, b;
    static uint8_t before[ppc::PAGE_COUNT];
    for (auto& byte : a) byte = uint8_t(rng());
    for (auto [id, op, control, implementation] : pairs) {
        const bool floating = op <= Op::mul_float;
        const bool rhs = op >= Op::add || op == Op::write_word;
        for (unsigned i = 0; i < count; ++i) {
            ppc::Context x{}, y{};
            for (auto& reg : x.r) reg = rng();
            for (auto& reg : x.f) {
                reg.u0 = uint64_t(rng()) << 32 | rng();
                reg.u1 = uint64_t(rng()) << 32 | rng();
            }
            for (auto& flag : x.cr) flag = rng() & 15;
            x.so = rng() & 1;
            x.fpscr = rng() & 4;
            x.lr = rng();
            x.ctr = rng();
            const uint32_t list = 0x200, bank = 0x400 + 32 * (i & 15);
            const uint32_t target = i % 9 == 0 ? 0x1ffe : 0x2000 + 4 * (rng() % 1024);
            const uint32_t index = i % 7 == 0 ? 0xffffff : i % 7 == 1 ? 0 : rng() & 0xffffff;
            const uint32_t lhs = i < 256 ? edge[i & 15] : rng();
            const uint32_t arg = i < 256 ? edge[i >> 4] : rng();
            x.r[3] = 0x100;
            x.r[4] = arg;
            x.r[rhs ? 5 : 4] = ((i & 255) << 24) | index;
            if (i < 256) x.f[1].ps0 = ppc::from_single(arg);
            ppc::st32(x, a.data(), x.r[3] + 8, list);
            const bool skip = op == Op::divide && !arg;
            ppc::st32(x, a.data(), list + 4 * (i & 15), skip ? 0xdffff000u : bank);
            ppc::st32(x, a.data(), bank + (floating ? 4 : 12), target - 4 * index);
            ppc::st32(x, a.data(), target, lhs);
            std::memcpy(&y, &x, sizeof x);
            b = a;
            std::memset(ppc::g_dirty, 0, sizeof before);
            control(x, a.data());
            std::memcpy(before, ppc::g_dirty, sizeof before);
            std::memset(ppc::g_dirty, 0, sizeof before);
            implementation(y, b.data());
            const bool cpu = std::memcmp(&x, &y, sizeof x) == 0;
            const bool pages = std::memcmp(before, ppc::g_dirty, sizeof before) == 0;
            if (!cpu || a != b || !pages) {
                std::fprintf(stderr, "%s vector %u: cpu=%d memory=%d dirty=%d\n",
                             id, i, int(cpu), int(a == b), int(pages));
                return 1;
            }
        }
    }
    std::printf("%zu operations, %zu matching vectors (entire context, memory and dirty map)\n",
                pairs.size(), pairs.size() * count);
    return pairs.empty() ? 1 : 0;
}
