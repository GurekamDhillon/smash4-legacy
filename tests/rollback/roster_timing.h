// SPDX-License-Identifier: GPL-3.0-or-later
// Extra offline branches. These are pad inputs, never fighter-state writes.
#pragma once
#include "../../runtime/os/os.h"
#include <array>
#include <string_view>

namespace roster_timing {
enum class Mode { invalid, standard, extended };
constexpr Mode parse(int argc, std::string_view last) {
    if (argc == 10)
        return Mode::standard;
    return argc == 11 && last == "--timing-batch" ? Mode::extended : Mode::invalid;
}

struct Selection {
    Mode mode = Mode::invalid;
    const char *saves = nullptr;
};
// Preserve both original forms. The optional snapshot always comes last.
constexpr Selection selection(int argc, const char *const *argv) {
    const char *saves = nullptr;
    if (argc == 12 || argc == 13) {
        if (std::string_view(argv[argc - 2]) != "--saves" || !*argv[argc - 1] ||
            std::string_view(argv[argc - 1]).starts_with("--"))
            return {};
        saves = argv[argc - 1];
        argc -= 2;
    }
    const auto mode = parse(argc, argc == 11 ? argv[10] : "");
    return mode == Mode::invalid ? Selection{} : Selection{mode, saves};
}

// In a mirror the two opposite releases are necessary to distinguish
// swapped inputs even when both expected fighter IDs are identical.
constexpr bool validSeats(Mode mode, unsigned a, unsigned b, unsigned left, unsigned right) {
    if (mode == Mode::invalid || !left || !right || left > 9 || right > 9)
        return false;
    return a != b || (mode == Mode::extended && left == right);
}

constexpr unsigned takeoff = 10, longest = 32;
enum class Action { jab, dash, jump };
struct Trial {
    const char *name;
    Action action;
    // Second A (zero for one jab), dash attack tick, or one full-hop bit per seat.
    unsigned value;
    constexpr unsigned length() const { return action == Action::jab ? longest : 18; }
    constexpr unsigned checkpoint() const {
        if (action == Action::jump)
            return takeoff - 3;
        return value ? value - 2 : 0;
    }
    constexpr bool full(unsigned seat) const { return (value & (1u << seat)) != 0; }

    // Miss only the requested attack, or predict the opposite release at
    // takeoff. All other axes and the approach are identical on both paths.
    constexpr os::Pad pad(os::PadKind kind, unsigned seat, unsigned startup, unsigned tick, bool predict) const {
        os::Pad p{kind};
        switch (action) {
        case Action::jab:
            if ((!tick && value) || (tick == value && !predict))
                p.buttons = os::PAD_A;
            break;
        case Action::dash:
            p.left_x = seat ? -1.f : 1.f;
            if (tick == value && !predict)
                p.buttons = os::PAD_A;
            break;
        case Action::jump:
            if (tick >= takeoff - startup && (tick < takeoff || (tick == takeoff && full(seat) != predict)))
                p.buttons = os::PAD_X;
            break;
        }
        return p;
    }
};

// The main 42 branches already sample attacks during dash at +2 and +6.
// Keep a long single-A control to distinguish a follow-up from automatic hits.
constexpr Trial trials[] = {
    {"jab_only", Action::jab, 0},    {"jab_8", Action::jab, 8},     {"jab_12", Action::jab, 12},
    {"jab_16", Action::jab, 16},     {"jab_20", Action::jab, 20},   {"jab_24", Action::jab, 24},
    {"dash_a_3", Action::dash, 3},   {"dash_a_4", Action::dash, 4}, {"dash_a_5", Action::dash, 5},
    {"dash_a_7", Action::dash, 7},   {"dash_a_8", Action::dash, 8},
    {"jump_ss", Action::jump, 0},    {"jump_fs", Action::jump, 1},
    {"jump_sf", Action::jump, 2},    {"jump_ff", Action::jump, 3},
};
constexpr unsigned count = std::size(trials);
} // namespace roster_timing
