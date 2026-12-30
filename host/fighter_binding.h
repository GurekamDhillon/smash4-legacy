// SPDX-License-Identifier: GPL-3.0-or-later
// A match binds each absolute seat to a fighter entry and a playable kind.
// Resolve current actor handles from the restored world on every pass.
#pragma once
#include "../game/runtime_adapter.h"

namespace host {
struct FighterSeat {
    uint32_t entry, kind;
    bool operator==(const FighterSeat&) const = default;
};
struct FighterKey {
    FighterSeat fighter;
    uint32_t handle; // opaque generation-bearing identity, never a host pointer
    bool operator==(const FighterKey&) const = default;
};
using FighterSeats = std::array<FighterSeat,driver::PLAYERS>;
using FighterOwners = std::array<std::optional<FighterKey>,driver::PLAYERS>;
struct FighterCallback {
    FighterKey key;
    gameplay::FighterEvents event;
};
using FighterCallbacks = std::array<std::optional<FighterCallback>,driver::PLAYERS>;

// A missing actor must be confirmed by the owner table. A lost callback
// must never be treated as a stock loss or clear a player's input history.
inline bool valid_owners(const FighterSeats& seats, const FighterOwners& owners) {
    for (size_t i=0; i<seats.size(); ++i) {
        if (seats[i].entry>=8 || seats[i].kind>=58 ||
            (owners[i] && owners[i]->fighter!=seats[i])) return false;
        for (size_t j=0; j<i; ++j) {
            if (seats[i].entry==seats[j].entry ||
                (owners[i] && owners[j] && owners[i]->handle==owners[j]->handle)) return false;
        }
    }
    return true;
}

struct FighterRouting {
    gameplay::Events events{};
    std::array<std::optional<size_t>,driver::PLAYERS> seat_for_callback{};

    gameplay::Effects callback_order(const gameplay::Effects& effects) const {
        gameplay::Effects result{};
        for (size_t i=0; i<seat_for_callback.size(); ++i)
            if (auto seat=seat_for_callback[i]) result[i]=effects[*seat];
        return result;
    }
};

inline std::optional<FighterRouting> bind_fighters(const FighterSeats& seats,
        const FighterOwners& owners, const FighterCallbacks& callbacks) {
    if (!valid_owners(seats,owners)) return {};
    FighterRouting bound{};
    for (size_t i=0; i<callbacks.size(); ++i) {
        const auto& cb=callbacks[i];
        if (!cb) continue;
        if (!cb->event.present) return {};
        size_t seat=0;
        while (seat<owners.size() && owners[seat]!=cb->key) ++seat;
        if (seat==owners.size() || bound.events[seat].present) return {};
        bound.events[seat]=cb->event;
        bound.seat_for_callback[i]=seat;
    }
    for (size_t i=0; i<owners.size(); ++i)
        if (bool(owners[i])!=bound.events[i].present) return {};
    return bound;
}
} // namespace host
