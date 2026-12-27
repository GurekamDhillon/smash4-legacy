// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -O2 tests/netplay/axis_coverage.cpp -o build/axis_coverage
// Input: consecutive independent 8-byte records. Each holds two signed-byte
// (X,Y,CX,CY) samples, 80 = full tilt. No buttons, triggers or timing inferred.
// Reports filter coverage only. No network, gameplay or rollback measurement.
#include "../../host/subframe.h"
#include <algorithm>
#include <cstdio>
#include <fstream>

namespace {
using namespace host::subframe;
using Count = unsigned long long;

int scale(int raw) {
    const int magnitude = (std::min(80, std::abs(raw)) * 100 + 40) / 80;
    return raw < 0 ? -magnitude : magnitude; // nearest, ties away from zero
}

Values sample(const int8_t* axes) {
    Values v{};
    v.kind = 3; // GameCube, runtime/os/os.h
    for (int i = 0; i < 4; ++i) v.axes[i] = scale(axes[i]);
    return v;
}

bool sent(const Values& before, const Values& after) {
    Stream stream;
    Bytes old{}, next{};
    if (!encode(before, old) || !encode(after, next) || !stream.committed(1, 1, old))
        std::exit(1);
    int calls = 0;
    const auto result = stream.observe({1, 2, 1, 4000}, next, [&](int target, const Bytes& pad) {
        ++calls;
        return target == 2 && pad == next;
    });
    if (result == Result::Sent && calls == 1) return true;
    if (result == Result::Quiet && calls == 0) return false;
    std::fputs("Unexpected sender result or delivery.\n", stderr);
    std::exit(1);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fputs("Usage: axis_coverage <signed-axis-pairs.bin>\n", stderr);
        return 2;
    }
    std::ifstream input(argv[1], std::ios::binary);
    int8_t pair[8];
    const int8_t zero[4]{};
    const auto neutral = sample(zero);
    Count pairs = 0, changed = 0, fired = 0, edges = 0, returns = 0, return_sent = 0;
    while (input.read(reinterpret_cast<char*>(pair), sizeof pair)) {
        const auto a = sample(pair), b = sample(pair + 4);
        const bool fire = sent(a, b);
        ++pairs;
        changed += a != b;
        fired += fire;
        edges += crossed(a, b);
        if (a != b && b == neutral) {
            ++returns;
            return_sent += fire;
        }
    }
    if (!pairs || !input.eof() || input.bad() || input.gcount()) {
        std::fputs("Expected a nonempty readable file of complete 8-byte pairs.\n", stderr);
        return 2;
    }
    std::printf("pairs=%llu changed=%llu sent=%llu edges=%llu returns=%llu returns_sent=%llu\n",
                pairs, changed, fired, edges, returns, return_sent);
    for (int axis = 0; axis < 4; ++axis) {
        int count = 0;
        for (int i = -80; i <= 80; ++i) for (int j = -80; j <= 80; ++j) {
            int8_t axes[8]{};
            axes[axis] = int8_t(i);
            axes[4 + axis] = int8_t(j);
            count += sent(sample(axes), sample(axes + 4));
        }
        std::printf("axis%d=%d/25921\n", axis, count);
    }
    int8_t shield[8]{0, -50, 0, 0, 0, -53, 0, 0};
    auto a = sample(shield), b = sample(shield + 4);
    a.buttons = b.buttons = 16; // PAD_L
    std::printf("held_L_y_minus50_to_minus53=%d\n", int(sent(a, b)));
    return 0;
}
