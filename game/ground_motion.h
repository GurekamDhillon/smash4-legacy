// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "parameters.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace gameplay::ground {
// A restored physics callback, not an input classifier. Supply the fighter's
// adjusted speed cap, walk scale and effective floor friction multiplier.
enum class Action { Wait, Walk };
struct Snapshot {
    Action action;
    float traction, cap, scale;
};
struct Motion {
    float acceleration;
    std::optional<float> walk_x0;
};

inline bool valid(const Parameters& p, const Snapshot& g) {
    if (g.action != Action::Wait && g.action != Action::Walk) return false;
    if (!(g.traction >= 0 && g.traction < 10000 && p.ground_friction > 0 &&
          p.ground_friction < 10000 && p.walk_max_vel > 0 && p.walk_max_vel < 10000)) return false;
    if (g.action == Action::Wait) return true;
    return g.scale > 0 && g.scale < 10000 && g.cap > 0 && g.cap < 10000 &&
           p.walk_accel_mul > 0 && p.walk_accel_mul < 10000 &&
           p.walk_accel_base >= 0 && p.walk_accel_base < 10000;
}

inline Motion step(const Parameters& p, const Snapshot& g, float speed, float stick) {
    // ft_80084F3C doubles braking only in ordinary wait above walk speed.
    // Walking through zero uses plain traction, even with excess momentum.
    const bool walk = g.action == Action::Walk;
    const float target = walk ? stick * p.walk_max_vel * g.scale : 0;
    Motion out{};
    if (walk) out.walk_x0 = target * 1.3f;
    if (target == 0) {
        const float brake = p.ground_friction * (!walk && std::abs(speed) > p.walk_max_vel ? 2.f : 1.f);
        out.acceleration = -std::clamp(speed, -brake, brake);
    } else {
        // ftWalkCommon_800E0060 and ftCommon_CalcGroundAccel_DashRun.
        // Work along the intended direction. Opposing momentum takes the
        // full impulse, even if the resulting speed would pass the target.
        const float sign = stick > 0 ? 1.f : -1.f;
        float impulse = std::abs(stick) * p.walk_accel_mul * g.scale + p.walk_accel_base * g.scale;
        const float ratio = speed / target;
        if (ratio > 0 && ratio < 1) impulse *= (1 - ratio) * .5f;
        const float along = sign * speed;
        const float aim = std::abs(target);
        if (along >= 0 && along + impulse > aim) {
            impulse = -p.ground_friction;
            if (along + impulse < aim) impulse = aim - along;
            if (along + impulse > g.cap) impulse = g.cap - along;
        }
        out.acceleration = sign * impulse;
    }
    // SetSelfMovementFromGroundedMovement scales acceleration before
    // projection. The guest owns the floor normal and integrates once.
    if (g.traction < 1) out.acceleration *= g.traction;
    return out;
}
} // namespace gameplay::ground
