// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "influence.h"
#include "parameters.h"
#include "../net/session_types.h"
#include <cmath>
#include <limits>
#include <optional>

namespace gameplay {
// PLAN section 9 and Melee fighter.c (x204_knockbackFrameDecay) reduce
// launch magnitude along its direction. For neutral cardinal launches the
// orthogonal component stays exactly zero without trigonometry.
// Caller supplies resolved KB at release, excluding grounded and
// special launches. Keep self-motion, gravity and hitstun eligibility separate.
class AirLaunch {
public:
    enum class Axis { Right, Left, Up, Down, Directional };

private:
    static bool valid(mu_net::GameplayProfile profile, const Rules& r, float kb) {
        if (profile != mu_net::GameplayProfile::Legacy ||
            !std::isfinite(kb) || kb < 0.f ||
            r.launch_speed_per_knockback != .03f ||
            r.hitstun_per_knockback != .4f || r.launch_speed_decay != .051f)
            return false;
        // A finite but enormous supplied value can round every decrement
        // back to the same speed. Do not start an unending launch.
        const float speed = kb * r.launch_speed_per_knockback;
        return speed == 0.f || speed - r.launch_speed_decay != speed;
    }

public:
    static std::optional<AirLaunch> start(mu_net::GameplayProfile profile,
                                          const Rules& r, float kb, Axis axis) {
        if (!valid(profile,r,kb)) return std::nullopt;
        switch (axis) {
        case Axis::Left: case Axis::Right: case Axis::Up: case Axis::Down:
            return AirLaunch(r, kb, axis);
        default:
            return std::nullopt;
        }
    }

    // The host supplies resolved, pre-DI knockback. Reaction::release
    // already steered it once. Never rotate the outgoing vector again.
    static std::optional<AirLaunch> from_release(mu_net::GameplayProfile profile,
            const Rules& r, float kb, Axis axis, influence::Velocity before,
            std::optional<influence::Velocity> released = {}) {
        if (axis != Axis::Directional) {
            auto launch = start(profile, r, kb, axis);
            if (!launch || launch->velocity() != before || (released && *released != before))
                return std::nullopt;
            return launch;
        }
        if (!valid(profile, r, kb)) return std::nullopt;
        const float speed = kb * r.launch_speed_per_knockback;
        // The larger projected component loses at least half a decrement.
        // Refuse a scale at which even that can round away.
        if ((kb && !speed) || speed - r.launch_speed_decay * .5f == speed) return std::nullopt;
        const auto aligned = [](influence::Velocity v, double expected) {
            // Only the input check uses wider arithmetic. Allow rounding
            // of binary32 components, never an absolute floor near zero.
            constexpr double tolerance = 4 * std::numeric_limits<float>::epsilon();
            return std::isfinite(v.x) && std::isfinite(v.y) &&
                   std::abs(std::hypot(double(v.x), double(v.y)) - expected) <= expected * tolerance;
        };
        if (!aligned(before, speed) ||
            (released && !aligned(*released, std::hypot(double(before.x), double(before.y)))))
            return std::nullopt;
        AirLaunch launch(r, kb, axis);
        launch.vector_ = released.value_or(before);
        return launch;
    }

    // One call per simulation tick after release, including replay.
    void tick(bool frozen) {
        if (frozen) return;
        if (axis_ != Axis::Directional) {
            launch_.tick(rules_);
            return;
        }
        // fighter.c, ordinary GA_Air. Recompute the current direction each
        // tick. The cutoff is strict, and the decrement is radial.
        const float x = vector_.x, y = vector_.y, decay = rules_.launch_speed_decay;
        if (std::sqrt(x*x + y*y) < decay) {
            vector_ = {};
            return;
        }
        const float angle = std::atan2(y, x);
        vector_.x -= decay * std::cos(angle);
        vector_.y -= decay * std::sin(angle);
    }

    influence::Velocity velocity() const {
        const float speed = launch_.speed;
        if (speed == 0.f) return {};
        switch (axis_) {
        case Axis::Left:  return {-speed, 0.f};
        case Axis::Right: return {speed, 0.f};
        case Axis::Up:    return {0.f, speed};
        case Axis::Down:  return {0.f, -speed};
        case Axis::Directional: return vector_;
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
    influence::Velocity vector_{};
};
} // namespace gameplay
