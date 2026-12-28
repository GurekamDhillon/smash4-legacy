// SPDX-License-Identifier: GPL-3.0-or-later
// Rewindable decisions for an ordinary fighter. The game resolver owns
// collision eligibility, animation time, actual collisions and branching.
#pragma once
#include "power_shield.h"
#include "tech_contact.h"

namespace gameplay::defense_input {

enum class GuardCheck { None, Raise, Convert, Continue };
struct Event {
    // Present only at an input timer update, including the neutral sample.
    // This is the fighter's resolved pressure, after controller mapping.
    std::optional<float> pressure{};
    std::optional<tech::Contact> contact{};
    GuardCheck guard = GuardCheck::None;
    // GuardOn age for Convert, completed GuardReflect updates for Continue.
    unsigned age = 0;
};

struct Result {
    std::optional<tech::Decision> contact{};
    std::optional<shield::PowerWindow> power{};
    bool entered = false;
    bool operator==(const Result&) const = default;
};

constexpr bool valid(const Event& e) {
    if (e.pressure && !(*e.pressure >= 0 && *e.pressure <= 1)) return false;
    if (e.contact && (!tech::valid(*e.contact) || e.guard != GuardCheck::None)) return false;
    switch (e.guard) {
    case GuardCheck::Raise: return e.pressure.has_value() && e.age == 0;
    case GuardCheck::Convert: return e.pressure.has_value();
    case GuardCheck::Continue: return true;
    case GuardCheck::None: return e.age == 0;
    }
    return false;
}

struct State {
    tech::Timers timers{};
    unsigned trigger_age = shield::trigger_inactive;
    float last_pressure = 0;
    uint32_t previous = 0;
    bool reflecting = false;
    unsigned completed = 0;

    constexpr Result step(const Event& e, uint32_t buttons, uint32_t shoulders,
                          uint32_t jumps, int facing, float x, float y) {
        Result out{};
        const auto rising = buttons & ~previous;
        if (e.pressure) {
            timers.advance(rising & shoulders, rising & jumps);
            trigger_age = shield::next_trigger_age(trigger_age, last_pressure, *e.pressure);
            last_pressure = *e.pressure;
            previous = buttons;
        }
        if (e.contact) out.contact = tech::decide(timers, *e.contact, facing, x, y);
        if (e.guard == GuardCheck::Continue) {
            if (reflecting) {
                // Hitlag can repeat an age. Only a restored snapshot or a
                // fresh entry can make an expired window eligible again.
                if (e.age > completed) completed = e.age;
                out.power = shield::power_window(completed);
            }
        } else {
            reflecting = false;
            if (e.guard == GuardCheck::Raise || e.guard == GuardCheck::Convert) {
                const std::optional<unsigned> age = e.guard == GuardCheck::Convert
                    ? std::optional<unsigned>{e.age} : std::nullopt;
                if (shield::power_eligible(rising & shoulders, trigger_age, age)) {
                    trigger_age = shield::trigger_inactive;
                    completed = 0;
                    reflecting = out.entered = true;
                    out.power = shield::power_window(0);
                }
            }
        }
        return out;
    }
};
} // namespace gameplay::defense_input
