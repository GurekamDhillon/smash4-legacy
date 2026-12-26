// SPDX-License-Identifier: GPL-3.0-or-later
// One instance per simulation. Include this value in the frame checkpoint.
// Raw sticks, releases and held buttons are never delayed by the action buffer.
#pragma once
#include "../runtime/driver/driver.h"
#include <array>
#include <cstdint>

namespace gameplay {
struct Press {
    uint32_t buttons = 0;
    os::Pad at_press{};
    unsigned age = 0;
};

class ButtonBuffer {
    struct Tick { uint32_t unused = 0; os::Pad pad{}; };
    static constexpr int capacity = 11;
    std::array<Tick, capacity> history{};
    int newest = 0, window = 0;
    os::Pad previous{};
public:
    int frames() const { return window; }
    bool configure(int age) {
        if (age < 0 || age >= capacity) return false;
        if (window != age) {
            history = {};
            window = age;
        }
        return true;
    }
    void push(const os::Pad& input) {
        if (input.kind != previous.kind || input.kind == os::PadKind::None) {
            history = {};
            previous = {};
        }
        if (input.kind == os::PadKind::None) return;
        newest = (newest + 1) % capacity;
        history[newest] = {input.buttons & ~previous.buttons, input};
        previous = input;
    }
    // The caller supplies eligible actions. Take one edge, oldest first,
    // only once. Simultaneous unrelated buttons remain independently eligible.
    bool take(uint32_t eligible, Press& out) {
        for (int age = window; age >= 0; --age) {
            auto& sample = history[(newest + capacity - age) % capacity];
            uint32_t match = sample.unused & eligible;
            if (!match) continue;
            const uint32_t button = match & (0u - match);
            sample.unused &= ~button;
            out = {button, sample.pad, unsigned(age)};
            return true;
        }
        out = {};
        return false;
    }
    const os::Pad& live() const { return previous; }
};

struct Switches {
    bool jump_grab = false, jump_up_smash = false, glide_toss = false;
    bool teeter_cancel = false, taunt_cancel = false;
};
enum class Cancel { JumpGrab, JumpUpSmash, GlideToss, Teeter, Taunt, DashAttackUpSmash };
constexpr bool allow(const Switches& s, Cancel action, unsigned state_age) {
    switch (action) {
    case Cancel::JumpGrab: return s.jump_grab;
    case Cancel::JumpUpSmash: return s.jump_up_smash;
    case Cancel::GlideToss: return s.glide_toss;
    case Cancel::Teeter: return s.teeter_cancel;
    case Cancel::Taunt: return s.taunt_cancel;
    case Cancel::DashAttackUpSmash: return state_age < 2; // section 9, zero-based
    }
    return false;
}

// A proposed input interpretation for playtesting. The host supplies its
// own calibrated flick/neutral edges and the fighter's eligible state window.
// Keep the turn immediate. An early return to neutral changes the follow-up.
enum class Turn { None, ReverseDash, PivotSlide, ReverseJump };
struct DashTurn {
    bool pending = false;
    Turn update(bool can_turn, bool opposite_flick, bool neutral, bool jump, bool can_pivot) {
        if (pending && jump) { pending = false; return Turn::ReverseJump; }
        if (pending && neutral && can_pivot) { pending = false; return Turn::PivotSlide; }
        if (can_turn && opposite_flick) {
            pending = !jump;
            return jump ? Turn::ReverseJump : Turn::ReverseDash;
        }
        if (!can_pivot) pending = false;
        return Turn::None;
    }
};

struct SpecialTurn {
    int original_facing = 1;
    bool before = false, open = false;
    void start(int facing, bool back_before, bool reversible) {
        original_facing = facing;
        before = back_before;
        open = reversible;
    }
    // The gesture window comes from the move. A held direction cannot
    // repeatedly reverse a special, and excluded moves cannot reverse at all.
    bool finish(bool in_window, bool back_flick, int& facing, float& speed) {
        if (!in_window) open = false;
        if (!open || !back_flick) return false;
        open = false;
        facing = before ? original_facing : -original_facing;
        speed = -speed;
        return true;
    }
};

struct Controls {
    std::array<ButtonBuffer, driver::PLAYERS> buttons{};
    std::array<DashTurn, driver::PLAYERS> turn{};
    std::array<SpecialTurn, driver::PLAYERS> special{};
    Switches switches{};
    void push(const driver::Pads& pads) {
        for (int slot = 0; slot < driver::PLAYERS; ++slot) {
            if (pads.player[slot].kind != buttons[slot].live().kind) {
                turn[slot] = {};
                special[slot] = {};
            }
            buttons[slot].push(pads.player[slot]);
        }
    }
};
} // namespace gameplay
