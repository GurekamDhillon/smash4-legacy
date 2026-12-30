// SPDX-License-Identifier: GPL-3.0-or-later
// Frame-local action requests and ordinary air-dodge movement. See TECHNIQUES.md.
#pragma once
#include "controls.h"
#include "parameters.h"
#include <cmath>

namespace gameplay {
struct DacusFrame {
    unsigned age = 0;
    bool dash_attack = false;
    bool grounded = false;
    bool cancel_allowed = false;
    bool up_smash = false;
    bool conflicting_action = false;
};

class Dacus {
    bool held = false, spent = false;
public:
    // Sample even outside dash attack so that a held request cannot become
    // fresh at entry. A rejected request does not enter the action buffer.
    constexpr bool update(const DacusFrame& tick) {
        const bool pressed = tick.up_smash && !held;
        held = tick.up_smash;
        if (!tick.dash_attack) {
            spent = false;
            return false;
        }
        if (!pressed || spent || !tick.grounded || !tick.cancel_allowed ||
            tick.conflicting_action || !allow({}, Cancel::DashAttackUpSmash, tick.age))
            return false;
        spent = true;
        return true; // Change to up smash while preserving the current slide.
    }
};

enum class DodgeOrigin { Ground, JumpTakeoff, Airborne };
// Only the collision resolver may issue a landing event. Passing through a
// platform, brushing a wall and approaching a surface are not landings.
enum class DodgeContact { None, Wall, Ceiling, PassedPlatform, LandFloor, LandPlatform };
enum class DodgeLanding { None, Special, Wavedash, Waveland };
struct DodgeResult {
    DodgeLanding kind = DodgeLanding::None;
    float ground_speed = 0.f;
    float lag = 0.f;
};

class AirDodgeSlide {
    DodgeOrigin origin = DodgeOrigin::Ground;
    float vx = 0.f, vy = 0.f;
    bool horizontal = false;
public:
    constexpr bool active() const { return origin != DodgeOrigin::Ground; }
    constexpr float x() const { return vx; }
    constexpr float y() const { return vy; }
    constexpr void interrupt() { *this = {}; }

    // The caller supplies an eligible motion, a fresh L/R edge and filtered
    // normalized axes. This is the normal EscapeAir branch, without item use.
    bool begin(const Rules& rules, DodgeOrigin from, bool eligible, bool shoulder_edge,
               float stick_x, float stick_y) {
        if (active() || (from != DodgeOrigin::JumpTakeoff && from != DodgeOrigin::Airborne) ||
            !eligible || !shoulder_edge || !(std::abs(stick_x) <= 1.f) ||
            !(std::abs(stick_y) <= 1.f)) return false;
        origin = from;
        if (std::abs(stick_x) < .25f && std::abs(stick_y) < .25f) return true;
        horizontal = stick_x != 0.f;
        // atan2 rounds pi and pi/2 to float. A straight left dodge would
        // otherwise gain opposite Y velocities for +0 and -0 stick Y, and
        // a vertical dodge could transfer stray horizontal speed on landing.
        if (stick_x == 0.f || stick_y == 0.f) {
            vx = horizontal ? std::copysign(rules.air_dodge_speed, stick_x) : 0.f;
            vy = horizontal ? 0.f : std::copysign(rules.air_dodge_speed, stick_y);
            return true;
        }
        const float angle = std::atan2(stick_y, stick_x);
        vx = rules.air_dodge_speed * std::cos(angle);
        vy = rules.air_dodge_speed * std::sin(angle);
        return true;
    }
    // A script may replace ordinary decay with its own physics.
    constexpr void decay(const Rules& rules) {
        if (!active()) return;
        vx *= rules.air_dodge_decay;
        vy *= rules.air_dodge_decay;
    }
    constexpr void replace_velocity(float x, float y) {
        if (!active()) return;
        vx = x;
        vy = y;
        horizontal = x != 0.f;
    }
    constexpr DodgeResult contact(const Rules& rules, DodgeContact event) {
        if (!active() || (event != DodgeContact::LandFloor && event != DodgeContact::LandPlatform))
            return {};
        DodgeLanding kind = DodgeLanding::Special;
        if (horizontal && vx != 0.f)
            kind = origin == DodgeOrigin::JumpTakeoff ? DodgeLanding::Wavedash : DodgeLanding::Waveland;
        const DodgeResult landing{kind, vx, rules.air_dodge_landing_lag};
        interrupt();
        return landing;
    }
};
} // namespace gameplay
