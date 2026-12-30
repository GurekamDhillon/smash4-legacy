// SPDX-License-Identifier: GPL-3.0-or-later
// v304 status transition at the guest decision point. The caller resolves the
// current fighter and samples the gate BEFORE landing initialization. No
// prediction of a clear, contact or move end from animation length.
#pragma once
#include "parameters.h"
#include <optional>

namespace gameplay {
enum class AirRoute { Unknown, Common, PelletSequence };

struct AerialEntry {
    AirRoute route = AirRoute::Unknown;
    uint32_t from = 0, to = 0;
    uint32_t attack_motion = 0, landing_motion = 0;
    bool grounded = false, flag_at_decision = false;
};

// Only a committed AttackAir -> LandingAir edge can feed the common lag
// policy. Normal landings, interruptions, re-entry ticks and Mega Man's
// neutral pellet sequence stay under guest control.
inline std::optional<Aerial> aerial_entry(const AerialEntry& e) {
    if (e.route != AirRoute::Common || !e.grounded || !e.flag_at_decision ||
        e.from != 0x34 || e.to != 0x18 || e.attack_motion < 0x68 ||
        e.attack_motion > 0x6c || e.landing_motion != e.attack_motion + 5)
        return {};
    return static_cast<Aerial>(e.attack_motion - 0x68);
}
} // namespace gameplay
