// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fighter_binding.h"
#include "../game/aerial_entry.h"

namespace host {
// Capture the gate before landing initialization, then pair it with the
// committed transition on this simulation pass. Never reconstruct a gate
// from an animation clock or from the final flag value after initialization.
struct AerialDecision {
    FighterKey owner{};
    int frame=-1;
    gameplay::AerialEntry edge{};
};

// Use once on a fresh callback. On a correction the same owner and frame
// may have a different decision. A carried redraw uses saved effects.
// Success with no landing keeps ordinary landings and exceptions in guest
// control. A missing sample for a required decision must fail collection.
[[nodiscard]] inline bool bind_aerial_entry(FighterCallback& cb, int frame,
                                            const AerialDecision& decision) {
    if (!cb.event.present || cb.event.new_stock || cb.event.landing || frame<0 ||
        frame!=decision.frame || cb.key!=decision.owner) return false;
    cb.event.landing=gameplay::aerial_entry(decision.edge);
    return true;
}
} // namespace host
