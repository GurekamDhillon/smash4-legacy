// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>

namespace gameplay::platform {
// Resolver supplies the stock IASA slot only AFTER competing interrupts
// (including guard rolls and spot dodges) lose. Omit for special routes,
// airborne actions, SquatWait or other states. Repeat during a freeze.
enum class Action { Squat, Guard };
struct Window {
    Action action;
    uint8_t tilt_age; // active_timer.lstick.y
    bool platform;    // current supporting segment has LINE_FLAG_PLATFORM
    bool held_lr;     // resolved held shoulder bit, not a new button edge
    bool entered;     // first tick of this action, including same-action restart
};
constexpr bool valid(Window w) {
    return w.action == Action::Squat || w.action == Action::Guard;
}
// Resolver must enter Pass, clamp drift and skip the CURRENT floor only.
struct Pass {
    float vertical = -.5f;
    uint8_t tilt_age = 0xfe;
};
struct Latch {
    bool armed = false;
    unsigned remaining = 0;
    constexpr std::optional<Pass> step(Window w, float y, bool frozen) {
        if (!valid(w) || w.entered || w.action == Action::Guard) *this = {};
        if (!valid(w) || frozen) return {};
        const bool eligible = w.platform && y <= -.66f && w.tilt_age < 6;
        if (w.action == Action::Guard) {
            if (w.held_lr && eligible) return Pass{};
        } else if (!armed) {
            if (eligible) *this = {true, 2};
        } else if (remaining && --remaining == 0 && w.platform) {
            // No second stick test. If the floor is solid on this tick,
            // the attempt expires and cannot rearm until a new action.
            return Pass{};
        }
        return {};
    }
};
} // namespace gameplay::platform
