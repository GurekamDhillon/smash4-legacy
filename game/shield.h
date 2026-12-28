// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary Legacy guard impacts only. See SHIELD.md for the Melee reference
// and the distinction between leaving hitlag and dropping the shield.
#pragma once
#include "crouch.h"
#include <algorithm>
#include <optional>

namespace gameplay::shield {
using crouch::Stick;
enum class Tick { None, Impact, Frozen, Release };

struct Event {
    Tick tick = Tick::None;
    // Current collision result. No supporting floor means no displacement.
    std::optional<Stick> normal{};
    // Already resolved guard damage and light shield amount at impact.
    int damage = 0;
    float light = 0;
};

// A health callback is explicit. An omitted tick (including hitlag) keeps
// the current meter. The resolver owns shield input, hit timing and re-entry.
enum class MeterTick { Drain, Hit, DrainAndHit, Recover };
struct MeterEvent {
    MeterTick tick;
    float light = 0;
};
enum class Break { None, Depleted, Struck };
struct MeterResult {
    float health;
    Break broken = Break::None;
    constexpr bool operator==(const MeterResult&) const = default;
};

constexpr bool valid_meter(MeterEvent m, const Event& guard) {
    if (!(m.light >= 0 && m.light <= 1)) return false;
    switch (m.tick) {
    case MeterTick::Drain: return guard.tick == Tick::None;
    case MeterTick::Recover: return guard.tick == Tick::None && m.light == 0;
    case MeterTick::DrainAndHit:
    case MeterTick::Hit: return guard.tick == Tick::Impact && m.light == guard.light;
    }
    return false;
}

// Legacy ordinary guard only. Each callback resolves once. Emptying the
// meter while holding and breaking it with a strike have different outcomes.
struct Meter {
    float health = 60.f;
    MeterResult update(MeterEvent m, int damage) {
        if (m.tick == MeterTick::DrainAndHit) {
            const auto before = update({MeterTick::Drain, m.light}, 0);
            if (before.broken != Break::None) return before;
            m.tick = MeterTick::Hit;
        }
        if (m.tick == MeterTick::Recover) {
            health = std::min(60.f, health + .07f);
        } else {
            const bool hit = m.tick == MeterTick::Hit;
            const float reduction = m.light * (.3f - .1f) + .1f;
            const float cost = hit ? float(damage) * (1.f - reduction)
                                   : .14f * (m.light * (2.f - .1f) + .1f);
            health -= cost;
            if (health < 0) {
                health = hit ? 30.f : 0.f;
                return {health, hit ? Break::Struck : Break::Depleted};
            }
        }
        return {health};
    }
};

constexpr bool valid(const Event& e) {
    if (e.tick == Tick::None) return true;
    if (e.tick == Tick::Impact) return e.damage >= 0 && e.light >= 0 && e.light <= 1;
    if (e.tick != Tick::Frozen && e.tick != Tick::Release) return false;
    if (!e.normal) return true;
    const auto [x,y] = *e.normal;
    const float length2 = x*x + y*y;
    return y > 0 && length2 >= .9999f && length2 <= 1.0001f;
}

struct Result {
    // Denominator used by the guard animation rate, not an integer countdown.
    std::optional<float> stun{};
    Stick shift{};
    bool released = false;
    constexpr bool operator==(const Result&) const = default;
};

class Reaction {
    static constexpr int stale = 4;
    bool active = false;
    int side = 0, age = stale;
public:
    // The adapter validates the event before advancing the frame. Horizontal
    // flicks keep their own timer, independent of vertical SDI in damage.
    constexpr Result step(const Event& e, float main_x, bool allow_sdi) {
        if (e.tick == Tick::None) {
            *this = {};
            return {};
        }
        const float x = crouch::filtered({main_x,0}).x;
        const int direction = int(x > 0) - int(x < 0);
        if (e.tick == Tick::Impact) {
            active = true;
            side = direction;
            age = stale;
            const float reduction = e.light * (.70f - .05f) + .05f;
            return {1.5f * (float(e.damage) * (1.f - reduction)) + 2.f};
        }
        if (!active) return {};
        Result out{};
        if (e.tick == Tick::Frozen) {
            if (!direction) age = stale;
            else if (direction != side) age = 0;
            else if (age < stale) ++age;
            side = direction;
            if (!allow_sdi || age >= stale) return {};
        } else {
            // The post-hitlag callback uses held input without the flick
            // window or the permission check of the in-hitlag callback.
            active = false;
            out.released = true;
        }
        if (!e.normal || (x > -.7f && x < .7f)) return out;
        age = stale;
        const float distance = .66f * (x * (out.released ? 3.f : 6.f));
        out.shift = {e.normal->y * distance, -e.normal->x * distance};
        return out;
    }
};
} // namespace gameplay::shield
