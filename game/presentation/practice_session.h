// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "practice.h"

namespace presentation {
// Supplied from the live session, including on the first frame of a mode change.
struct PracticeMode {
    Profile profile = Profile::Vanilla;
    bool offline_training = false, online = false, tournament = false, competitive = false;

    bool allowed() const {
        return offline_training && profile == Profile::Legacy && !online && !tournament && !competitive;
    }
};

// Open after Training::start. Call either menu() or frame() per display tick,
// never both. Draw practice_screen(controls()) while the menu is visible.
// Close before replacing the guest or destroying the host.
class PracticeSession {
    Practice practice;
    MenuPads reader;
    std::array<uint32_t, PORTS> consumed{};
    std::array<bool, PORTS> stick{};
    static bool deflected(const os::Pad& pad) {
        return std::abs(pad.left_x) >= .3f || std::abs(pad.left_y) >= .3f;
    }

    bool active(PracticeMode mode) {
        if (!mode.allowed()) close();
        return practice.opened();
    }
public:
    bool open(gameplay::Training& training, PracticeHost& host, PracticeMode mode) {
        close();
        return mode.allowed() && practice.open(training, host, false, mode.profile);
    }
    void close() {
        practice.close();
        reader = {};
        consumed = {};
        stick = {};
    }
    const Practice& controls() const { return practice; }

    Event menu(PracticeMode mode, const driver::Pads& pads) {
        if (!active(mode)) return Event::None;
        const auto input = reader.read(pads);
        for (int i = 0; i < PORTS; ++i) {
            // Returning from the menu while holding B, Start or a direction
            // must not turn that same press into a guest action.
            consumed[i] = input.plugged[i] ? pads.player[i].buttons : 0;
            stick[i] = input.plugged[i] && deflected(pads.player[i]);
        }
        return practice.tick(input);
    }
    Practice::Step frame(PracticeMode mode, driver::Pads pads, bool tech_now = false) {
        if (!active(mode)) return Practice::Step::Closed;
        const auto input = reader.read(pads); // Seed edges before entering the menu.
        for (int i = 0; i < PORTS; ++i) {
            auto& pad = pads.player[i];
            if (!input.plugged[i] || input.initial[i]) {
                consumed[i] = 0;
                stick[i] = false;
            }
            consumed[i] &= pad.buttons;
            pad.buttons &= ~consumed[i];
            if (!deflected(pad)) stick[i] = false;
            if (stick[i]) pad.left_x = pad.left_y = 0;
        }
        return practice.frame(pads, tech_now);
    }
    bool save(PracticeMode mode, unsigned slot) {
        return active(mode) && practice.save(slot);
    }
    gameplay::Training::Loaded load(PracticeMode mode, unsigned slot) {
        return active(mode) ? practice.load(slot) : gameplay::Training::Loaded::Missing;
    }
};
} // namespace presentation
