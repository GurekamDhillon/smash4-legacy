// SPDX-License-Identifier: GPL-3.0-or-later
// A match binds each absolute seat to a fighter entry and a playable kind.
// Resolve current actor handles from the restored world on every pass.
#pragma once
#include "../game/runtime_adapter.h"
#include <functional>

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

// The entry table and the actor registry must agree before collecting events.
// No entry row means the read failed. Only a matching row with an explicitly
// absent handle denotes a stock gap. Zero is a live handle.
struct FighterEntry {
    uint32_t entry=8; // an uninitialized row cannot confirm absence at entry 0
    std::optional<uint32_t> handle;
};

// Both readers must query the same restored simulation frame. The registry
// returns its own full generation-bearing key, not the key used to look it up.
template<class EntryAt, class ActorAt>
inline std::optional<FighterOwners> resolve_fighter_owners(
        const FighterSeats& seats, EntryAt entry_at, ActorAt actor_at) {
    if (!valid_owners(seats,{})) return {};
    FighterOwners owners{};
    for (size_t i=0; i<seats.size(); ++i) {
        const std::optional<FighterEntry> row=entry_at(seats[i].entry);
        if (!row || row->entry!=seats[i].entry) return {};
        if (!row->handle) continue;
        owners[i]=actor_at(*row->handle);
        if (!owners[i] || owners[i]->handle!=*row->handle) return {};
    }
    if (!valid_owners(seats,owners)) return {};
    return owners;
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
        const FighterOwners& owners, const FighterCallbacks& callbacks,
        const FighterOwners& previous = {}) {
    if (!valid_owners(seats,owners) || !valid_owners(seats,previous)) return {};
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
    for (size_t i=0; i<owners.size(); ++i) {
        if (bool(owners[i])!=bound.events[i].present) return {};
        // A full handle names one generation of one actor. A new stock can
        // replace an actor, but cannot transfer the other seat's live handle
        // even if that seat disappeared or both stocks changed together.
        if (!owners[i]) continue;
        for (size_t j=0; j<previous.size(); ++j)
            if (j!=i && previous[j] && previous[j]->handle==owners[i]->handle) return {};
        // A confirmed gap already cleared the adapter. A direct replacement
        // must explicitly reset the seat before it can inherit buffered input,
        // launch or hitlag state. Never infer a stock loss from a handle alone.
        if (previous[i] && previous[i]!=owners[i] && !bound.events[i].new_stock)
            return {};
    }
    return bound;
}

template<class Match> class LandingFeedback;

// Simulation-thread bridge for DriverMatch::advance_with_fighters. All four
// hooks borrow the same restored world. Entry and registry reads must be pure.
// Callback order can change on every pass. Writes take absolute-seat keys
// and effects, including when replaying a saved, already confirmed picture.
template<class EntryAt, class ActorAt, class Collect, class Apply>
struct FighterBinding {
    const FighterSeats seats;
    EntryAt& entry_at;
    ActorAt& actor_at;
    Collect& collect;
    Apply& apply;

    template<class Match, class Observe, class Play, class Mark = std::nullptr_t>
    [[nodiscard]] bool advance(Match& match, const os::Pad* pad, Observe observe, Play play,
                               LandingFeedback<Match>& feedback, Mark mark = nullptr) const {
        auto lookup = [&](int n) {
            return resolve_fighter_owners(seats,
                [&](uint32_t entry) { return entry_at(n,entry); },
                [&](uint32_t handle) { return actor_at(n,handle); });
        };
        // Local to this advance. Never reuse ownership across a rewind.
        std::optional<FighterOwners> snapshot;
        int frame = 0;
        auto resolve = [&](int n) {
            frame = n;
            snapshot = lookup(n);
            return snapshot;
        };
        auto read = [&](int n, const driver::Pads& pads) -> std::optional<FighterCallbacks> {
            if (!snapshot || frame != n) return {};
            const std::optional<FighterCallbacks> rows = collect(n,pads);
            // Reject torn snapshots before pushing controls or rewinding the
            // adapter. A carried redraw skips collection and DriverMatch
            // checks the freshly resolved keys against the saved owners.
            if (!rows || lookup(n) != snapshot) return {};
            return rows;
        };
        return match.advance_with_fighters(pad,observe,play,feedback,seats,resolve,read,
                                           std::ref(apply),mark);
    }
};
} // namespace host
