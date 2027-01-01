// SPDX-License-Identifier: GPL-3.0-or-later
// Controller-only decision after the last recorded simulation tick.
#pragma once
#include "../../game/presentation/menu_pads.h"
#include "input_timing.h"
#include <chrono>
#include <algorithm>

namespace play {
class ReplayChoice {
public:
    enum class Result { Wait, Save, Discard, Interrupted };
    static constexpr auto limit = std::chrono::seconds(45);
    explicit ReplayChoice(InputTiming::Time now) : earliest(now), deadline(now + limit) {}
    unsigned remaining(InputTiming::Time now) const {
        if (now >= deadline) return 0;
        return unsigned(std::chrono::ceil<std::chrono::seconds>(deadline - std::max(now,earliest)).count());
    }

    Result tick(InputTiming::Time now, bool focused, const driver::Pads& pads,
                const InputTiming::Frame& samples) {
        if (decision != Result::Wait) return decision;
        if (now >= deadline) return decision = Result::Interrupted;
        if (!focused) {
            earliest = now;
            buttons = {};
            armed = {};
            return decision;
        }
        const auto input = buttons.read(pads);
        constexpr auto choices = presentation::MENU_NEXT | presentation::MENU_CANCEL;
        uint32_t held = 0, pressed = 0;
        for (int i = 0; i < driver::PLAYERS; ++i) {
            const auto& read = samples.reads[i];
            // Keyboard fallback and XInput can both present as Pro. Require
            // a fresh neutral sample after a source change or focus loss.
            if (!input.plugged[i] || input.initial[i] ||
                (read && (keyboard[i] != read->keyboard || port[i] != read->port)))
                armed[i] = false;
            held |= input.held[i] & choices;
            if (!read || !input.plugged[i]) continue;
            if (read->at < earliest || read->at > now) { armed[i] = false; continue; }
            keyboard[i] = read->keyboard;
            port[i] = read->port;
            if (armed[i]) pressed |= input.pressed[i] & choices;
            armed[i] = !(input.held[i] & choices);
        }
        // Opposite choices from the two players do nothing. Wait for a new edge.
        if (held == pressed && pressed == presentation::MENU_NEXT) decision = Result::Save;
        if (held == pressed && pressed == presentation::MENU_CANCEL) decision = Result::Discard;
        return decision;
    }

private:
    InputTiming::Time earliest, deadline;
    std::array<unsigned,driver::PLAYERS> port{};
    Result decision = Result::Wait;
    presentation::MenuPads buttons;
    std::array<bool, driver::PLAYERS> armed{}, keyboard{};
};
} // namespace play
