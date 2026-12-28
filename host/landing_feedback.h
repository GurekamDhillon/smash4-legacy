// SPDX-License-Identifier: GPL-3.0-or-later
// One simulation-thread instance per Legacy match, including rematches.
// Match is a DriverMatch or DriverPeer, and both references outlive this object.
#pragma once
#include "../game/runtime_adapter.h"
#include <utility>

namespace host {
template<class Match>
class LandingFeedback {
    using Adapter = gameplay::RuntimeAdapter;
    Adapter& adapter;
    const Match& match;
    std::array<Adapter::Picture, driver::MOST_CAPTURES> pending{};
    uint64_t published = 0, newest = 0;
    bool accepts(int number) const {
        if (number < 1 || number <= match.confirmed()) return false;
        const auto n = uint64_t(number);
        return n > published && n <= newest + 1 && n - published <= pending.size() &&
               (n - 1 == adapter.frame() || adapter.can_restore(n - 1));
    }
public:
    struct Frame {
        Adapter::Picture picture;
        Adapter::Tints players; // absolute game slots, never reordered for the local peer
    };

    LandingFeedback(Adapter& actor, const Match& source) : adapter(actor), match(source) {}
    LandingFeedback(const LandingFeedback&) = delete;
    LandingFeedback& operator=(const LandingFeedback&) = delete;

    bool belongs_to(const Match& source) const { return &source == &match; }

    // Run on each restored simulation pass, before driver::step. Read one
    // coherent event snapshot. Missing data is distinct from absent fighters.
    // A failed write is terminal: the host must discard this match.
    template<class Read, class Apply>
    [[nodiscard]] bool prepare(int number, const driver::Pads& pads, gameplay::Controls& state,
                               Read& read, Apply& apply, uint32_t& digest) {
        if (!accepts(number)) return false;
        const std::optional<gameplay::Events> events = read(number, pads);
        if (!events) return false;
        state.push(pads, {(*events)[0].hitlag, (*events)[1].hitlag});
        gameplay::Effects effects{};
        if (!corrected(number, state, *events, effects)) return false;
        return apply(number, std::as_const(state), std::as_const(effects), digest);
    }

    // Use instead of adapter.corrected() in DriverMatch's action callback.
    // Never re-sample controllers. The adapter restores the fighter state
    // and the current pass replaces the token for each replayed picture.
    [[nodiscard]] bool corrected(int number, gameplay::Controls& pushed,
                                 const gameplay::Events& events, gameplay::Effects& effects) {
        effects = {};
        if (!accepts(number) || !adapter.corrected(number, pushed, events, effects)) return false;
        const auto n = uint64_t(number);
        pending[n % pending.size()] = adapter.picture();
        newest = n;
        return true;
    }

    // Call once per Completed.number in the confirmed-frame observer.
    // Pair only with the original picture of that simulation pass. Copy
    // players for presentation. Repeated draws reuse the same frame value.
    [[nodiscard]] std::optional<Frame> take(int number) {
        if (number < 1 || number > match.confirmed()) return {};
        const auto n = uint64_t(number);
        if (n != published + 1 || n > newest) return {};
        Frame frame{pending[n % pending.size()], {}};
        if (frame.picture.frame != n || !adapter.tints(frame.picture, frame.players)) return {};
        published = n;
        return frame;
    }
};
} // namespace host
