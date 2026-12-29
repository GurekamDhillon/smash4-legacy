// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../net/session_types.h"
#include <algorithm>
#include <optional>
#include <span>

namespace modes {
// Rules for a private singles room. Stage numbers are content-specific.
// The host supplies only approved Final Destination / Omega stage pairs.
struct SinglesStage {
    uint16_t stage;
    uint8_t alternate;
    bool operator==(const SinglesStage&) const = default;
};

struct Singles {
    // A versioned rules ID binds no items and no custom moves to the
    // descriptor. The game must also enforce those switches before play.
    static constexpr uint32_t rules = 0x46470101;
    mu_net::SessionDescriptor descriptor;
    static constexpr bool items = false;
    static constexpr bool custom_moves = false;

    static std::optional<Singles> resolve(mu_net::SessionDescriptor base,
                                          std::span<const SinglesStage> approved) {
        const SinglesStage pick{base.stage,base.alt_stage};
        if (std::find(approved.begin(),approved.end(),pick)==approved.end() ||
            !mu_net::validate(base,nullptr) || base.route!=mu_net::Route::P2PDirect ||
            (base.rules_profile && base.rules_profile!=rules)) return {};
        base.rules_profile=rules;
        base.stocks=2;
        base.timer_seconds=300;
        base.features &= ~mu_net::kFeaturePauseAllowed;
        return Singles{std::move(base)};
    }

    // Never normalize the invitation. Reject a peer advertising the preset
    // with different effective settings, physics, content or seats.
    bool accepts(const mu_net::SessionDescriptor& offered) const {
        if (!mu_net::validate(offered,nullptr)) return false;
        std::vector<uint8_t> local, remote;
        mu_net::serialize(descriptor,local);
        mu_net::serialize(offered,remote);
        return local==remote;
    }
};
} // namespace modes
