// SPDX-License-Identifier: GPL-3.0-or-later
// Legacy common guard only. The adapter owns admission, collisions and rollback.
// See POWER_SHIELD.md for the NTSC 1.02 table and callback convention.
#pragma once
#include <optional>

namespace gameplay::shield {

// One resolved analog sample on an input-timer update. Entry consumes the
// timer. A held trigger cannot rearm until it falls below threshold.
inline constexpr unsigned trigger_inactive = 254;
constexpr unsigned next_trigger_age(unsigned previous_age, float previous, float current) {
    if (!(current >= .25f)) return trigger_inactive;
    if (previous < .25f) return 0;
    return previous_age < trigger_inactive ? previous_age + 1 : trigger_inactive;
}

// Null guard_age means a fresh guard entry. Supply the actual GuardOn
// counter only when converting an existing guard during its input check.
constexpr bool power_eligible(bool hard_press, unsigned trigger_age,
                              std::optional<unsigned> guard_age = {}) {
    return hard_press && trigger_age < 2 && (!guard_age || *guard_age < 2);
}

struct PowerWindow {
    bool reflect; // reflector timing only, no projectile collision claim
    bool guard;   // ordinary shield-contact timing
    constexpr bool operator==(const PowerWindow&) const = default;
};

// Count completed GuardReflect animation updates since successful entry.
// Both flags start enabled and clear only after their counters cross zero.
constexpr PowerWindow power_window(unsigned animation_ticks) {
    return {animation_ticks <= 1, animation_ticks <= 3};
}

} // namespace gameplay::shield
