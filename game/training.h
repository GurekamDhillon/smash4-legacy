// SPDX-License-Identifier: GPL-3.0-or-later
// Offline only. Long-lived slots are input tapes plus value state, never
// serialized native stacks. Driver checkpoints are a short-lived fast path.
#pragma once
#include "controls.h"
#include <string>
#include <vector>

namespace gameplay {
enum class Tech { Miss, InPlace, Left, Right, Random };
enum class Tint { Normal, Hitstun, Actionable };

constexpr Tint training_tint(bool enabled, bool hitstun, bool can_act) {
    return !enabled ? Tint::Normal : hitstun ? Tint::Hitstun : can_act ? Tint::Actionable : Tint::Normal;
}
struct TrainingState {
    Controls controls{};
    Tech cpu = Tech::Miss;
    bool show_status = true;
    uint32_t sequence = 1;
    // One call per tech opportunity, on the simulation thread. Save the
    // sequence with the slot so loading a drill reproduces the same choice.
    os::Pad tech_input(os::PadKind kind) {
        auto action = cpu;
        if (action == Tech::Random) {
            sequence = sequence * 1664525u + 1013904223u;
            action = Tech(sequence >> 30);
        }
        os::Pad pad{kind};
        if (kind == os::PadKind::None || action == Tech::Miss) return pad;
        pad.buttons = os::PAD_R;
        if (action == Tech::Left) pad.left_x = -1;
        if (action == Tech::Right) pad.left_x = 1;
        return pad;
    }
};

class Training {
    struct Slot {
        bool occupied = false;
        std::vector<driver::Pads> inputs;
        TrainingState state{};
        driver::Hashes hashes{};
        uint32_t pictures = 0;
    };
    std::string image, game, saves;
    uint64_t ticks = 0;
    std::vector<driver::Pads> tape;
    std::array<Slot, 4> slots{};
    bool active = false;

    bool boot() const {
        os::Options options{ticks, game.empty() ? nullptr : game.c_str(), saves.empty() ? nullptr : saves.c_str()};
        return driver::start(image.c_str(), options);
    }
    static bool matches(const Slot& s) {
        return driver::frame() == s.inputs.size() && driver::pictures() == s.pictures && driver::hashes() == s.hashes;
    }
public:
    TrainingState state{};
    enum class Loaded { Missing, Checkpoint, Replayed, Failed };
    bool start(const char* path, const os::Options& options = {}) {
        if (!path || !*path) return false;
        image = path;
        game = options.game ? options.game : "";
        saves = options.saves ? options.saves : "";
        ticks = options.start_time;
        state = {};
        tape.clear();
        slots = {};
        return active = boot();
    }
    bool step(const driver::Pads& pads) {
        if (!active || driver::frame() != tape.size()) return false;
        driver::capture();
        if (driver::step(pads) != driver::Step::Done) return active = false;
        state.controls.push(pads);
        tape.push_back(pads);
        return true;
    }
    // Produce a one-frame CPU input only on the caller's game-state signal.
    bool practice(driver::Pads pads, int cpu_slot, bool tech_now) {
        if (cpu_slot < 0 || cpu_slot >= driver::PLAYERS) return false;
        if (tech_now) pads.player[cpu_slot] = state.tech_input(pads.player[cpu_slot].kind);
        return step(pads);
    }
    bool save(unsigned index) {
        if (!active || index >= slots.size() || driver::frame() != tape.size()) return false;
        slots[index] = {true, tape, state, driver::hashes(), driver::pictures()};
        driver::capture();
        return true;
    }
    Loaded load(unsigned index) {
        if (index >= slots.size() || !slots[index].occupied) return Loaded::Missing;
        const Slot& s = slots[index];
        // Restoring by number alone is insufficient after branching.
        bool quick = active && driver::restore(s.inputs.size()) && matches(s);
        if (!quick) {
            active = false;
            if (!boot()) return Loaded::Failed;
            for (const auto& pad : s.inputs)
                if (driver::step(pad) != driver::Step::Done) return Loaded::Failed;
            if (!matches(s)) return Loaded::Failed;
        }
        state = s.state;
        tape = s.inputs;
        active = true;
        return quick ? Loaded::Checkpoint : Loaded::Replayed;
    }
};
} // namespace gameplay
