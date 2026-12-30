// SPDX-License-Identifier: GPL-3.0-or-later
// Feed resolved animation ticks here, never wall time. Bone transforms and
// hit eligibility come from the caller. An overlap is not a damage decision.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace gameplay::timeline {
struct Point {
    double x{}, y{}, z{};
    Point operator-(Point p) const { return {x-p.x,y-p.y,z-p.z}; }
    double dot(Point p) const { return x*p.x+y*p.y+z*p.z; }
    bool valid() const { return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z); }
};
struct Volume {
    Point a{}, b{};
    double radius{};
    bool valid() const { return a.valid()&&b.valid()&&std::isfinite(radius)&&radius>0; }
};
// A sphere is a capsule with coincident endpoints. Bone scaling, if any,
// must already be applied to the supplied world-space endpoints and radii.
inline std::optional<bool> overlaps(Volume capsule, Point center, double radius) {
    if (!capsule.valid()||!center.valid()||!std::isfinite(radius)||radius<=0) return {};
    Point d=capsule.b-capsule.a, v=center-capsule.a;
    const double length2=d.dot(d), projection=v.dot(d);
    if (!std::isfinite(length2)||!std::isfinite(projection)) return {};
    if (projection>=length2) v=center-capsule.b;
    else if (projection>0) {
        const double t=projection/length2;
        v=v-Point{d.x*t,d.y*t,d.z*t};
    }
    const double limit=capsule.radius+radius, separation=v.dot(v);
    if (!std::isfinite(limit*limit)||!std::isfinite(separation)) return {};
    return separation<=limit*limit;
}

enum class Op { Place, Remove, Clear };
struct Command {
    uint32_t tick{};
    Op op{};
    uint32_t slot{}, bone{};
    Volume local{};
    float damage{};
};
struct Active {
    // Borrowed commands must outlive the result. The same slot may have
    // new geometry on a later tick, so preserve the current command itself.
    std::array<const Command*,64> slots{};
    unsigned size{};
};
// Reconstruct from immutable commands. This works across skipped animation
// ticks, hitlag and arbitrary rollback without mutating the live timeline.
inline std::optional<Active> at(std::span<const Command> commands, uint32_t tick) {
    Active result{};
    uint32_t previous=0;
    for (const auto& c:commands) {
        if (!c.tick||c.tick<previous) return {};
        previous=c.tick;
        if (c.tick>tick) continue;
        if (c.op==Op::Clear) { result={}; continue; }
        if (c.slot>=result.slots.size()) return {};
        auto& entry=result.slots[c.slot];
        if (c.op==Op::Remove) {
            if (!entry) return {};
            entry=nullptr;
            --result.size;
        } else if (c.op==Op::Place) {
            if (!c.local.valid()||!std::isfinite(c.damage)||c.damage<0) return {};
            if (!entry) ++result.size;
            entry=&c;
        } else return {};
    }
    return result;
}
} // namespace gameplay::timeline
