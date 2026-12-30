// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fighter_binding.h"
#include <cmath>

namespace host {
// A reader supplies this by value from the current world. Read only enabled
// components. Do not retain pointers across an advance or a restore.
struct KineticSample {
    struct XY { float x=0, y=0; };
    FighterKey owner{};
    int frame=-1;
    bool suppressed=false;
    uint8_t enabled=0;
    std::array<XY,8> component{};

    // Select a subset of the enabled slots. The floor, launch and wind
    // contributions may be part of total motion without being self motion.
    std::optional<XY> sum(uint8_t selected) const {
        if ((suppressed && enabled) || (selected & ~enabled)) return {};
        XY total{};
        // Keep the source order and round each addition to binary32.
        for (int j=7; j>=0; --j) {
            if (!(selected & (1u << j))) continue;
            total.x += component[j].x;
            total.y += component[j].y;
            if (!std::isfinite(total.x) || !std::isfinite(total.y)) return {};
        }
        return total;
    }
};

// The action resolver identifies the self-motion components for this tick.
// No fallback to total displacement. The guest supplies launch velocity,
// eligibility and the fast-fall bit independently. Zero is a known empty
// subset. A missing classification must fail rather than stop the fighter.
inline bool bind_self_motion(FighterCallback& cb, int frame, const KineticSample& sample,
                             std::optional<uint8_t> self) {
    if (!self || !cb.event.present || frame<0 || frame!=sample.frame || cb.key!=sample.owner)
        return false;
    const auto v=sample.sum(*self);
    if (!v) return false;
    cb.event.speed=v->x;
    if (cb.event.fall) cb.event.fall->vertical=v->y;
    return true;
}
} // namespace host
