// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary eligible launches. See DEFENSE.md for ordering and exclusions.
#pragma once
#include "crouch.h"
#include <cmath>
#include <numbers>

namespace gameplay::influence {
using crouch::Stick;
struct Velocity {
    float x = 0, y = 0;
    constexpr bool operator==(const Velocity&) const = default;
};

// Signed square of the component perpendicular to the incoming launch.
// The controller adapter supplies gate-normalized samples in game coordinates.
inline Velocity steer(Velocity v, Stick raw) {
    const auto s = crouch::filtered(raw);
    const float length2 = v.x*v.x + v.y*v.y;
    if (length2 < 1.e-5f || (!s.x && !s.y) || !std::isfinite(length2)) return v;
    const float cross = v.x*s.y - v.y*s.x;
    if (cross == 0.f) return v;
    const float ratio = (cross*cross) / length2;
    const float delta = std::copysign(ratio, cross) * (std::numbers::pi_v<float> / 10.f);
    const float a = std::atan2(v.y, v.x) + delta;
    const float length = std::sqrt(length2);
    return {length * std::cos(a), length * std::sin(a)};
}

struct Exit {
    Stick shift{};
    Velocity launch{};
    bool consumed = false;
};

// Snapshot one value per victim including all axis ages. No screen-space
// position, stage collision, tumble selection or button history belongs here.
class Reaction {
    crouch::DamageShift shift{};
    bool pending = false;
public:
    constexpr void begin(Stick stick_at_impact) {
        shift.begin(stick_at_impact);
        pending = true;
    }
    // A pad change cannot cancel a fighter's pending launch. Treat the
    // replacement's initial direction as held, not a new SDI flick.
    constexpr void rebind(Stick current) {
        if (pending) shift.begin(current);
    }
    constexpr Stick tick(Stick main, bool sdi_allowed = true) {
        return shift.during(main, sdi_allowed);
    }
    inline Exit release(Stick main, Stick secondary, Velocity before_di,
                        bool can_steer = true) {
        if (!pending) return {{}, before_di, false};
        pending = false;
        const Stick offset = shift.exit(main, secondary);
        return {offset, can_steer ? steer(before_di, main) : before_di, true};
    }
    constexpr void reset() { *this = {}; }
};
} // namespace gameplay::influence
