// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../net/session_types.h"
#include <optional>

namespace gameplay::attack {
// docs/PLAN.md section 9. The hit resolver identifies an individual
// operation by its source, never by the magnitude or the attacker's percent.
// Unresolved includes combined values such as rage already mixed with Aura.
enum class Modifier { Unresolved, GlobalRage, FreshBonus, Staling, FighterSpecific, Other };

// Supply the same scalar immediately before and after ONE native modifier.
// Feed the chosen value into subsequent operations, including any knockback
// calculation that consumes damage. Repeat for a separate knockback bonus.
// Read from the restored attack state. The fighter owns the stale queue,
// hit eligibility, side effects, order and rounding. Never divide a final
// damage or launch value by an assumed factor to reconstruct the input.
constexpr std::optional<float> select(mu_net::GameplayProfile profile, Modifier source,
                                      float before, float applied) {
    using Profile = mu_net::GameplayProfile;
    if (profile == Profile::Vanilla) return applied;
    if (profile != Profile::Legacy) return {};
    switch (source) {
    case Modifier::GlobalRage:
    case Modifier::FreshBonus:
        return before;
    case Modifier::Staling:
    case Modifier::FighterSpecific:
    case Modifier::Other:
        return applied;
    case Modifier::Unresolved:
        break;
    }
    return {};
}
} // namespace gameplay::attack
