// SPDX-License-Identifier: GPL-3.0-or-later
// Two-player Legacy cliff decisions. Checkpoint the pair with both fighters.
// The caller supplies collision connectivity, callback order and eligible
// animation/input ticks. Airborne movement and invulnerability stay in the guest.
#pragma once
#include "ledge.h"
#include <array>

namespace gameplay::ledge {
class Pair {
    struct Seat {
        int facing = 0;
        Wait wait{};
        Cooldown lock{};
    };
    std::array<Seat,2> seats{};
public:
    int holder(int slot) const { return seats.at(slot).facing; }
    unsigned cooldown(int slot) const { return seats.at(slot).lock.remaining; }
    void reset(int slot) { seats.at(slot) = {}; }
    void leave(int slot) { seats.at(slot).facing = 0; }
    void advance_lock(int slot) { seats.at(slot).lock.advance(); }
    void animate(int slot) {
        auto& s = seats.at(slot);
        if (s.facing) s.wait.animate();
    }

    // Call in the game's collision traversal order. The first successful
    // catch is immediately visible to the next claimant on a connected edge.
    int try_catch(int slot, Contact c, bool connected_left, bool connected_right,
                  float main_y, float percent) {
        auto& s = seats.at(slot);
        if (s.facing || !(main_y >= -1 && main_y <= 1) ||
            !(percent >= 0 && percent <= std::numeric_limits<float>::max())) return 0;
        const int other = seats[1-slot].facing;
        include_other(c, {other != 0,other,connected_left,connected_right});
        const int side = catch_facing(c,s.lock,main_y);
        if (side) {
            s.facing = side;
            s.wait = enter(percent);
        }
        return side;
    }

    std::optional<Choice> input(int slot, Input i) {
        auto& s = seats.at(slot);
        if (!s.facing || i.facing != s.facing) return {};
        const auto result = choose(s.wait,i);
        if (result && result->action != Action::Wait) {
            if (result->releases_with_cooldown()) s.lock.release();
            leave(slot);
        }
        return result;
    }
};
} // namespace gameplay::ledge
