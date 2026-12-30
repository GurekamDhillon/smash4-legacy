// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary damage reactions. See CROUCH.md for ordering and source checks.
#pragma once
#include <cmath>
#include <cstdint>

namespace gameplay::crouch {
// Map the victim's motion before the hit. Holding down is not a pose.
enum class Pose : std::uint8_t { Other, Squat, SquatWait, SquatRv };

constexpr bool eligible(Pose pose) {
    return pose == Pose::Squat || pose == Pose::SquatWait;
}

// The input is the hit's unmodified knockback. Apply once, before armor,
// damage-state selection, launch angle, velocity and hitstun.
constexpr float knockback(Pose pre_hit, float base) {
    return eligible(pre_hit) ? base * (2.f / 3.f) : base;
}

// Integer damage as passed to the normal fighter hitlag calculation.
// Each truncation is observable, especially with a non-unit hit multiplier.
inline float victim_hitlag(Pose pre_hit, int damage, float multiplier = 1.f,
                           float minimum = 0.f) {
    if (damage <= 0 || !std::isfinite(multiplier) || multiplier < 0.f ||
        !std::isfinite(minimum) || minimum < 0.f) return 0.f;
    const float base = std::trunc(static_cast<float>(damage) * (1.f / 3.f) + 3.f);
    float frames = std::trunc(base * multiplier);
    if (eligible(pre_hit)) frames = std::trunc(frames * (2.f / 3.f));
    if (frames < minimum) frames = minimum;
    return frames > 20.f ? 20.f : frames;
}

struct Stick {
    float x = 0.f, y = 0.f;
    constexpr bool operator==(const Stick&) const = default;
};

// Values come from the game's normalized stick sample. The caller decides
// whether a C-stick is available. Do not pass buffered button directions.
constexpr Stick filtered(Stick sample) {
    // The wire bounds each component independently. Melee clamps both
    // sticks radially before fighter dead zones. Keep S4's input precision
    // inside the gate and leave the original pad untouched.
    const float r2 = sample.x * sample.x + sample.y * sample.y;
    if (r2 > 1.f && sample.x >= -1.f && sample.x <= 1.f &&
        sample.y >= -1.f && sample.y <= 1.f) {
        const float radius = std::sqrt(r2);
        sample.x /= radius;
        sample.y /= radius;
    }
    auto axis = [](float v) {
        return (v >= -1.f && v < -.28f) || (v > .28f && v <= 1.f) ? v : 0.f;
    };
    return {axis(sample.x), axis(sample.y)};
}

// Per victim. Checkpoint this entire state together with damage and hitlag.
// Return position deltas only. Never force a landing or cancel hitstun.
class DamageShift {
    static constexpr std::uint8_t stale = 254;
    struct Axis {
        std::int8_t side = 0;
        std::uint8_t age = stale;
        static constexpr std::int8_t direction(float v) {
            return v >= .25f ? 1 : v <= -.25f ? -1 : 0;
        }
        constexpr void advance(float v) {
            const auto next = direction(v);
            if (!next) age = stale;
            else if (next != side) age = 0;
            else if (age < stale) ++age;
            side = next;
        }
    };
    Axis x{}, y{};
    bool active = false;

    static constexpr bool deflected(Stick v) {
        return v.x * v.x + v.y * v.y >= .7f * .7f;
    }
public:
    // Start only where damage installs the hitlag callbacks. An already-held
    // direction is stale on entry, even if it moved on the impact tick.
    constexpr void begin(Stick at_impact) {
        const auto v = filtered(at_impact);
        x = {Axis::direction(v.x), stale};
        y = {Axis::direction(v.y), stale};
        active = true;
    }
    // One call per subsequent input tick during damage hitlag. Timer ages
    // 0..3 qualify. A successful SDI consumes both axes, even on a diagonal.
    constexpr Stick during(Stick main, bool allow_sdi = true) {
        if (!active) return {};
        const auto v = filtered(main);
        x.advance(v.x);
        y.advance(v.y);
        if (!allow_sdi || (x.age >= 4 && y.age >= 4) || !deflected(v)) return {};
        x.age = y.age = stale;
        return {6.f * v.x, 6.f * v.y};
    }
    // Once on normal hitlag exit, before trajectory DI. No fresh flick
    // required for ASDI. A qualifying C-stick wins over the main stick.
    constexpr Stick exit(Stick main, Stick c_stick) {
        if (!active) return {};
        active = false;
        const auto c = filtered(c_stick);
        const auto v = deflected(c) ? c : filtered(main);
        return deflected(v) ? Stick{3.f * v.x, 3.f * v.y} : Stick{};
    }
};
} // namespace gameplay::crouch
