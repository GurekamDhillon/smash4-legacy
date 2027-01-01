// SPDX-License-Identifier: GPL-3.0-or-later
// One instance per simulation. Include this value in the frame checkpoint.
// Raw sticks, releases and held buttons are never delayed by the action buffer.
#pragma once
#include "l_cancel.h"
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
    // A live-edge transition (jump/dodge) already used these current
    // presses. Preserve older requests, unrelated edges and the held pad.
    void consume_live(uint32_t buttons) { history[newest].unused &= ~buttons; }
    // A new fighter has no outstanding actions. Keep the physical sample
    // solely to distinguish a continued hold from a fresh press.
    void clear_fighter(const os::Pad& pad) {
        history = {};
        newest = 0;
        previous = pad.kind == os::PadKind::None ? os::Pad{} : pad;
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
enum class Turn { None, ReverseDash, PivotSlide, ReverseJump, Foxtrot, PivotGrab };
struct DashTurn {
    bool pending = false;
    Turn update(bool can_turn, bool opposite_flick, bool neutral, bool jump, bool can_pivot) {
        // A new edge supersedes the old reversal, including when the new
        // action is unavailable. Never consume it as an old neutral return.
        if (opposite_flick) {
            pending = can_turn && can_pivot && !jump;
            if (!can_turn) return Turn::None;
            return jump ? Turn::ReverseJump : Turn::ReverseDash;
        }
        // Playtest rule: only the very next tick may convert this turn.
        const bool follow_up = pending && can_pivot;
        pending = false;
        if (follow_up && jump) return Turn::ReverseJump;
        if (follow_up && neutral) return Turn::PivotSlide;
        return Turn::None;
    }
};

enum class SpecialPhase { Outside, Before, Start, After };
struct SpecialTurn {
    int original_facing = 1;
    bool before = false, open = false;
    int held = 0, lead = 0;
    void start(int facing, bool back_before, bool reversible) {
        original_facing = facing;
        before = back_before;
        open = reversible && (facing == -1 || facing == 1);
        lead = 0;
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
    // One calibrated horizontal sample per input tick, including outside
    // the move. The move supplies both timing windows and one Start event.
    // A wavebounce's second back tap is relative to its turned facing.
    bool sample(SpecialPhase phase, bool left, bool right, bool reversible,
                int& facing, float& speed) {
        constexpr int conflict = 2;
        const int side = left && right ? conflict : int(right) - int(left);
        const bool flick = side && side != held && held != conflict;
        held = side;
        if (phase == SpecialPhase::Outside || side == conflict) {
            open = false;
            lead = 0;
        } else if (phase == SpecialPhase::Before) {
            open = false;
            if (flick) lead = side;
        } else if (phase == SpecialPhase::Start) {
            start(facing, lead == -facing, reversible);
        } else {
            lead = 0;
            const int required = before ? original_facing : -original_facing;
            return finish(reversible, flick && side == required, facing, speed);
        }
        return false;
    }
};

struct Controls {
    using Hitlag = std::array<bool, driver::PLAYERS>;
    std::array<ButtonBuffer, driver::PLAYERS> buttons{};
    std::array<DashTurn, driver::PLAYERS> turn{};
    std::array<SpecialTurn, driver::PLAYERS> special{};
    std::array<LCancel, driver::PLAYERS> l_cancel{};
    Switches switches{};
    // New stock or controller. Keep the player's window and landing preference.
    bool reset(int slot) {
        if (slot < 0 || slot >= driver::PLAYERS) return false;
        const int window = buttons[slot].frames();
        buttons[slot] = {};
        buttons[slot].configure(window);
        turn[slot] = {};
        special[slot] = {};
        l_cancel[slot].reset();
        return true;
    }
    void reset() {
        for (int slot = 0; slot < driver::PLAYERS; ++slot) reset(slot);
    }
    void push(const driver::Pads& pads, const Hitlag& hitlag = {}) {
        for (int slot = 0; slot < driver::PLAYERS; ++slot) {
            if (pads.player[slot].kind != buttons[slot].live().kind) reset(slot);
            buttons[slot].push(pads.player[slot]);
            l_cancel[slot].push(pads.player[slot], hitlag[slot]);
        }
    }
};
} // namespace gameplay
