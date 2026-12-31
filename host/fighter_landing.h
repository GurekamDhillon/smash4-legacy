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

// One status write, sampled in order, not a frame-end snapshot. Another
// write for this actor can follow in the same tick. Keep both getter
// observations full-width even when the destination is only 16 bits.
struct AerialCommit {
    FighterKey owner{};
    int frame=-1;
    std::optional<uint32_t> before{}, source{}, returned{}, stored{}, readback{};
    std::optional<uint32_t> sender{}; // earlier request, if observed
};

// Use once on a fresh callback. On a correction the same owner and frame
// may have a different decision. A carried redraw uses saved effects.
// Success with no landing keeps ordinary landings and exceptions in guest
// control. A missing sample for a required decision must fail collection.
[[nodiscard]] inline bool bind_aerial_entry(FighterCallback& cb, int frame,
                                            const AerialDecision& decision) {
    if (!cb.event.present || cb.event.new_stock || cb.event.landing || frame<0 ||
        frame!=decision.frame || cb.key!=decision.owner) return false;
    const auto& edge=decision.edge;
    // A normal landing has no aerial lag event, so the adapter's landing
    // branch cannot suppress earlier airborne requests. Retire them on
    // confirmed contact independently of the pre-initialization lag gate.
    // Leave any new impact or damage release to its own resolver.
    if (edge.grounded && edge.from==0x34 && (edge.to==0x16 || edge.to==0x18)) {
        cb.event.fall.reset();
        cb.event.drift_limit.reset();
        cb.event.basic_air_jump.reset();
        cb.event.continue_launch=false;
    }
    cb.event.landing=gameplay::aerial_entry(edge);
    return true;
}

[[nodiscard]] inline bool bind_aerial_entry(FighterCallback& cb, int frame,
                                            const AerialDecision& decision,
                                            const AerialCommit& commit) {
    const auto& edge=decision.edge;
    if (commit.owner!=cb.key || commit.frame!=frame ||
        edge.from>UINT16_MAX || edge.to>UINT16_MAX || commit.before!=edge.from ||
        commit.source!=edge.to || commit.returned!=edge.to || commit.stored!=edge.to ||
        commit.readback!=edge.to || (commit.sender && *commit.sender!=edge.to)) return false;
    return bind_aerial_entry(cb,frame,decision);
}
} // namespace host
