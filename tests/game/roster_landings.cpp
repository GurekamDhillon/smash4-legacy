// SPDX-License-Identifier: GPL-3.0-or-later
// Local parameter stream only. No fighter records are embedded in this test.
// The host selects lagged aerial landings. This does not detect a guest state.
#include "../../game/l_cancel.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <iostream>

using namespace gameplay;

namespace {
using Row = std::array<float, 5>;
bool exercise(const Row& row, os::PadKind kind, int i) {
    Parameters stats{};
    stats.landingairn_lag = row[0];
    stats.landingairf_lag = row[1];
    stats.landingairb_lag = row[2];
    stats.landingairhi_lag = row[3];
    stats.landingairlw_lag = row[4];
    const auto side = static_cast<Aerial>(i);
    const float full = row[i], fast = std::max(1.f, std::floor(full / 2.f));
    LCancel automatic;
    if (automatic.land(stats, side) != fast || automatic.flash() != LCancelFlash{}) return false;
    for (int age : {0, 6, 7, 8}) {
        std::array<LCancel, 2> players{};
        for (auto& state : players) state.configure(true);
        players[0].push({kind, os::PAD_L});
        players[1].push({kind, 0});
        const auto saved = players;
        auto play = [&](int delay) {
            for (int frame = 0; frame < delay; ++frame) {
                // Holding the trigger cannot create a second edge.
                players[0].push({kind, os::PAD_L});
                players[1].push({kind, 0});
            }
            const bool hit = delay < 7;
            if (players[0].land(stats, side) != (hit ? fast : full) ||
                players[1].land(stats, side) != full) return false;
            const auto a = players[0].flash(), b = players[1].flash();
            return a.amount > 0 && b.amount > 0 && (hit ? a.g > a.r : a.r > a.g) && b.r > b.g;
        };
        if (!play(age)) return false;
        const auto expected = players;
        players = saved;
        if (!play(age < 7 ? 7 : 6)) return false;
        players = saved;
        if (!play(age) || players != expected) return false;
    }
    return true;
}
} // namespace

int main() {
    unsigned count = 0;
    if (!(std::cin >> count) || count == 0 || count > 116) return 2;
    for (unsigned n = 0; n < count; ++n) {
        Row row;
        for (float& value : row)
            if (!(std::cin >> value) || !(value >= 1 && value <= 255)) return 2;
        for (int i = 0; i < 5; ++i)
            for (auto kind : {os::PadKind::GameCube, os::PadKind::GamePad, os::PadKind::Pro})
                if (!exercise(row, kind, i)) {
                    std::fprintf(stderr, "Mismatch in row %u side %d\n", n, i);
                    return 1;
                }
    }
    char extra;
    if (std::cin >> extra) return 2;
    std::printf("rows=%u sides=%u controller_cases=%u gameplay_accepted=0\n", count, count*5, count*15);
}
