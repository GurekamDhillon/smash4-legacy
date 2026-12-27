// SPDX-License-Identifier: GPL-3.0-or-later
// Bind already-loaded veteran parameters to the agreed external character IDs.
// The caller owns the content-versioned ID map. An outfit or slot is not an ID.
#pragma once
#include "runtime_adapter.h"
#include <span>

namespace gameplay {
struct VeteranId {
    uint8_t character;
    std::string code;
};

// Use only with a successful Table::load. A missing binding means the caller
// needs another fighter policy, never a fallback to the first veteran. Return
// the same values to the host's jump/launch resolver and RuntimeAdapter::start.
inline std::optional<MatchSetup> veteran_rules(
    const mu_net::SessionDescriptor& session, const Table& table,
    std::span<const VeteranId> ids, const std::array<FighterSetup,driver::PLAYERS>& calibration) {
    if (session.profile != Profile::Legacy) return {};
    std::array<const Parameters*,256> lookup{};
    for (const auto& row : ids) {
        auto& stats = lookup[row.character];
        if (stats) return {};
        stats = table.find(row.code);
        if (!stats) return {};
    }
    MatchSetup setup{table.rules,calibration};
    for (int i = 0; i < driver::PLAYERS; ++i) {
        const auto& player = session.players[i];
        const auto* stats = lookup[player.character];
        if (!player.present || !stats) return {};
        setup.players[i].stats = *stats;
    }
    return setup;
}
} // namespace gameplay
