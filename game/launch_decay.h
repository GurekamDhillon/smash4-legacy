// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "influence.h"
#include "parameters.h"
#include "../net/session_types.h"
#include <cmath>
#include <optional>

namespace gameplay {
// PLAN section 9 and Melee fighter.c (x204_knockbackFrameDecay) reduce
// launch magnitude along its direction. For neutral cardinal launches the
// orthogonal component stays exactly zero. No trig or per-axis double decay.
// Caller supplies resolved KB at release, excluding grounded, diagonal and
// special launches. Keep self-motion, gravity and hitstun eligibility separate.
class AirLaunch {
public:
    enum class Axis { Right, Left, Up, Down };

    static std::optional<AirLaunch> start(mu_net::GameplayProfile profile,
                                          const Rules& r, float kb, Axis axis) {
        if (profile != mu_net::GameplayProfile::Legacy ||
            !std::isfinite(kb) || kb < 0.f ||
            r.launch_speed_per_knockback != .03f ||
            r.hitstun_per_knockback != .4f || r.launch_speed_decay != .051f)
            return std::nullopt;
        // A finite but enormous supplied value can round every decrement
        // back to the same speed. Do not start an unending launch.
        const float speed = kb * r.launch_speed_per_knockback;
        if (speed > 0.f && speed - r.launch_speed_decay == speed) return std::nullopt;
        switch (axis) {
        case Axis::Left: case Axis::Right: case Axis::Up: case Axis::Down:
            return AirLaunch(r, kb, axis);
        default:
            return std::nullopt;
        }
    }

    // One call per simulation tick after release, including replay.
    void tick(bool frozen) {
        if (!frozen) launch_.tick(rules_);
    }

    influence::Velocity velocity() const {
        const float speed = launch_.speed;
        if (speed == 0.f) return {};
        switch (axis_) {
        case Axis::Left:  return {-speed, 0.f};
        case Axis::Right: return {speed, 0.f};
        case Axis::Up:    return {0.f, speed};
        case Axis::Down:  return {0.f, -speed};
        }
        return {};
    }

private:
    AirLaunch(const Rules& r, float kb, Axis axis)
        : rules_{r.launch_speed_per_knockback, r.hitstun_per_knockback,
                 r.launch_speed_decay, 0.f, 0.f, 0.f, 0.f},
          launch_(Launch::start(r, kb)), axis_(axis) {}
    Rules rules_;
    Launch launch_;
    Axis axis_;
};
} // namespace gameplay
