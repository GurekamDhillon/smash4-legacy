// SPDX-License-Identifier: GPL-3.0-or-later
// One instance per fighter. Copy the whole value with every rollback checkpoint.
#pragma once
#include "parameters.h"
#include "../runtime/os/os.h"

namespace gameplay {
struct LCancelFlash {
    float r = 1, g = 1, b = 1, amount = 0;
    bool operator==(const LCancelFlash&) const = default;
};

class LCancel {
    static constexpr uint8_t window = 7, duration = 10;
    bool manual_ = false, held_ = false, pressed_ = false, success_ = false;
    uint8_t age_ = 255, flash_age_ = duration;
    os::PadKind kind_ = os::PadKind::None;

    static bool shoulder(const os::Pad& p) {
        const auto digital = os::PAD_L | os::PAD_R | os::PAD_ZR;
        if (p.kind == os::PadKind::GameCube) {
            // Z is ZR on the GC adapter. Triggers have already been calibrated.
            auto down = [](float v) { return v > .30f && v <= 1.f; };
            return (p.buttons & digital) || down(p.left_trigger) || down(p.right_trigger);
        }
        return (p.kind == os::PadKind::GamePad || p.kind == os::PadKind::Pro)
            && (p.buttons & (digital | os::PAD_ZL));
    }
public:
    bool manual() const { return manual_; }
    void configure(bool manual) {
        if (manual == manual_) return;
        manual_ = manual;
        // Changing the option while holding shield cannot manufacture an edge.
        age_ = 255;
        pressed_ = success_ = false;
        flash_age_ = duration;
    }
    void reset() {
        const bool keep = manual_;
        *this = {};
        manual_ = keep;
    }
    // A fighter can disappear or be replaced while its controller stays
    // connected. Forget the old timer, hitlag edge and tint, but require
    // an actual release before a held shoulder can count for a new stock.
    void clear_fighter() {
        const auto held_kind = held_ ? kind_ : os::PadKind::None;
        reset();
        kind_ = held_kind;
        held_ = kind_ != os::PadKind::None;
    }

    // Sample once per simulation tick, before checking the landing transition.
    // Melee retains pressed buttons during hitlag. A held button by itself
    // never refreshes the timer, even when the other trigger is also pressed.
    void push(const os::Pad& pad, bool hitlag = false) {
        if (flash_age_ < duration) ++flash_age_;
        if (kind_ != pad.kind || pad.kind == os::PadKind::None) {
            kind_ = pad.kind;
            held_ = pressed_ = false;
            age_ = 255;
        }
        const bool now = shoulder(pad);
        pressed_ = (now && !held_) || (hitlag && pressed_);
        held_ = now;
        if (pressed_) age_ = 0;
        else if (age_ < 255) ++age_;
    }

    // Call only on entry to a lagged LandingAir state. Ordinary landings and
    // auto-cancel windows bypass this event. Both successful paths use the
    // same integer action duration, preserving fractional table values.
    float land(const Parameters& p, Aerial side) {
        const float half = landing(p, side);
        if (manual_) {
            success_ = age_ < window;
            flash_age_ = 0;
            if (!success_) return half * 2.f;
        }
        return std::max(1.f, std::trunc(half));
    }

    // A pure sample for the fighter's render pass. Reading it cannot extend
    // the flash or alter the controller, even on repeated draws of one tick.
    LCancelFlash flash() const {
        if (flash_age_ >= duration) return {};
        const float amount = .85f * std::min(1.f, (duration - flash_age_) * .25f);
        return success_ ? LCancelFlash{.12f, 1.f, .12f, amount}
                        : LCancelFlash{1.f, .06f, .05f, amount};
    }
    bool operator==(const LCancel&) const = default;
};
} // namespace gameplay
