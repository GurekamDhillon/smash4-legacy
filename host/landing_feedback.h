// SPDX-License-Identifier: GPL-3.0-or-later
// One simulation-thread instance per Legacy match, including rematches.
// Match is a DriverMatch or DriverPeer, and both references outlive this object.
#pragma once
#include "../game/runtime_adapter.h"

namespace host {
template<class Match>
class LandingFeedback {
    using Adapter = gameplay::RuntimeAdapter;
    Adapter& adapter;
    const Match& match;
    std::array<Adapter::Picture, driver::MOST_CAPTURES> pending{};
    uint64_t published = 0, newest = 0;
public:
    struct Frame {
        Adapter::Picture picture;
        Adapter::Tints players; // absolute game slots, never reordered for the local peer
    };

    LandingFeedback(Adapter& actor, const Match& source) : adapter(actor), match(source) {}
    LandingFeedback(const LandingFeedback&) = delete;
    LandingFeedback& operator=(const LandingFeedback&) = delete;

    // Use instead of adapter.corrected() in DriverMatch's action callback.
    // Never re-sample controllers. The adapter restores the fighter state
    // and the current pass replaces the token for each replayed picture.
    [[nodiscard]] bool corrected(int number, gameplay::Controls& pushed,
                                 const gameplay::Events& events, gameplay::Effects& effects) {
        effects = {};
        if (number < 1 || number <= match.confirmed()) return false;
        const auto n = uint64_t(number);
        if (n <= published || n > newest + 1 || n - published > pending.size() ||
            !adapter.corrected(number, pushed, events, effects)) return false;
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
