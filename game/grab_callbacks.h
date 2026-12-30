// SPDX-License-Identifier: GPL-3.0-or-later
// This is a resolver-side checkpoint. Commands use one-based script ticks,
// never OMO length or field 2. The caller determines contact, legal windows,
// throw choice and any interruption. Call advance on a script tick only.
#pragma once
#include <cstdint>

namespace gameplay {
class GrabCallbacks {
public:
    enum class Entry { Standing, Running };
    enum class Direction { Forward, Back, Up, Down };
    enum class State { Idle, Held, Pummel, Windup, Escaped, Released };
    enum class Pulse { None, Pummel, Release };
    constexpr State state() const { return phase; }
    constexpr Entry entry() const { return kind; }
    constexpr Direction direction() const { return aim; }
    constexpr bool contact(Entry which) {
        if (phase!=State::Idle || (which!=Entry::Standing && which!=Entry::Running)) return false;
        kind=which;
        phase=State::Held;
        return true;
    }
    // One connected pummel at the first active tick, not one per active frame.
    // Completing this window does not itself grant permission to throw.
    constexpr bool pummel(unsigned first, unsigned exclusive_end) {
        if (phase!=State::Held || !first || first>=exclusive_end || exclusive_end>1025) return false;
        phase=State::Pummel;
        age=0;
        command=first;
        last=exclusive_end-1;
        return true;
    }
    constexpr bool windup(Direction d, unsigned application) {
        if (phase!=State::Held || d<Direction::Forward || d>Direction::Down ||
            !application || application>1024) return false;
        phase=State::Windup;
        age=0;
        command=application;
        aim=d;
        return true;
    }
    constexpr bool escape() {
        if (phase!=State::Held && phase!=State::Pummel) return false;
        phase=State::Escaped;
        return true;
    }
    constexpr Pulse advance() {
        if (phase==State::Pummel) {
            if (++age==last) phase=State::Held;
            return age==command ? Pulse::Pummel : Pulse::None;
        }
        if (phase==State::Windup && ++age==command) {
            phase=State::Released;
            return Pulse::Release;
        }
        return Pulse::None;
    }
private:
    State phase=State::Idle;
    Entry kind=Entry::Standing;
    Direction aim=Direction::Forward;
    unsigned age=0,command=0,last=0;
};
} // namespace gameplay
