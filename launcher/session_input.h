// SPDX-License-Identifier: GPL-3.0-or-later
// Input providers are polled at display deadlines, never while replaying a frame.
#pragma once
#include "../host/driver_pad.h"
#include "../host/gc_report.h"
#include <chrono>
#include <span>

namespace launcher::io {
enum class Phase { Early, Revised, Commit };

// Use the absolute 60000/1001 cadence. Only the scripted gesture probe may
// recover a whole missed window. Its timeout and packet clock never move.
class InputCadence {
    using Time = std::chrono::steady_clock::time_point;
    Time origin;
    static constexpr auto phase(int tick) {
        return std::chrono::microseconds(tick * 1001000LL / 60);
    }
public:
    int rebases = 0;
    explicit InputCadence(Time start) : origin(start) {}
    Time deadline(int tick) const { return origin + phase(tick + 1); }
    Time recover(int tick, Time now) {
        if (now >= deadline(tick)) {
            origin = now - phase(tick);
            ++rebases;
        }
        return deadline(tick);
    }
};

struct InputProvider {
    virtual ~InputProvider() = default;
    virtual bool sample(int frame, Phase phase, os::Pad& result) = 0;
};

class ScriptInput final : public InputProvider {
    std::span<const os::Pad> script;
public:
    explicit ScriptInput(std::span<const os::Pad> frames) : script(frames) {}
    bool sample(int frame, Phase, os::Pad& result) override {
        if (frame < 0 || size_t(frame) >= script.size()) return false;
        result = script[frame];
        return true;
    }
};

// Loopback diagnostic only. Change exactly three pairs of provisional
// samples at the tail of a recording. Always commit the original sample.
class GestureInput final : public InputProvider {
    std::span<const os::Pad> script;
    bool target(size_t frame) const {
        const auto stride = script.size() > 240 ? size_t(80) : (script.size() - 1) / 3;
        const auto left = script.size() - frame;
        return left == stride || left == stride * 2 || left == stride * 3;
    }
public:
    explicit GestureInput(std::span<const os::Pad> frames) : script(frames) {}
    bool valid() const {
        if (script.size() < 16) return false;
        for (size_t i = 1; i < script.size(); ++i) {
            if (!target(i)) continue;
            if (script[i].kind == os::PadKind::None || script[i].kind != script[i-1].kind ||
                ((script[i-1].buttons | script[i].buttons) & os::PAD_X)) return false;
        }
        return true;
    }
    bool sample(int frame, Phase phase, os::Pad& result) override {
        if (frame < 0 || size_t(frame) >= script.size()) return false;
        result = script[frame];
        if (phase != Phase::Commit && target(frame)) {
            result.buttons |= os::PAD_X;
            result.left_x = phase == Phase::Early ? .90f : -.90f;
        }
        return true;
    }
};

// A deterministic source for testing a controller that changes between polls.
// The final positions match simulated_script in client.py. Earlier samples
// can still see the previous position, including after an initial revision.
class SyntheticInput final : public InputProvider {
    int slot;
public:
    explicit SyntheticInput(int slot) : slot(slot) {}
    bool sample(int frame, Phase phase, os::Pad& result) override {
        if (slot < 0 || slot > 1 || frame < 0) return false;
        const int period = 3 + slot;
        int change = frame / period;
        if (frame && !(frame % period) &&
            (phase == Phase::Early || (phase == Phase::Revised && change % 5 == 3))) --change;
        const int x = ((change * period + slot) * 19) % 201 - 100;
        const int button = change % 5;
        if (slot == 1) {
            constexpr uint32_t held[] = {0, os::PAD_A, os::PAD_B, os::PAD_X, os::PAD_DOWN};
            result = {os::PadKind::Pro, held[button], x / 100.0f};
            return true;
        }
        // Synthesize the 37-byte adapter report rather than opening any USB device.
        static constexpr host::AdapterCalibration calibration{
            {128, 128, 128, 128, 0, 0}, {100, 100, 100, 100}, {100, 100, 100, 100, 100, 100}};
        constexpr uint8_t held[] = {0, 1, 2, 4, 64};
        const std::array<uint8_t, 37> report{0x21, 0x10, held[button], 0, uint8_t(128 + x), 128, 128, 128};
        return host::decode_adapter(report.data(), report.size(), 0, calibration, result) ==
               host::AdapterStatus::Connected;
    }
};

// The target frame is zero based. A stalled simulation may skip sampling.
// It cannot recommit a past input, skip a commit, or revise a final input.
class Sampler {
    InputProvider& source;
    Phase previous = Phase::Commit;
    host::pad_wire::Bytes last{};
    bool read(int target, Phase phase, os::Pad& result, host::pad_wire::Bytes& packed) {
        os::Pad raw{};
        return source.sample(target, phase, raw) && host::pad_wire::pack(raw, packed) &&
               host::pad_wire::unpack(packed, result);
    }
public:
    int commits = 0, early = 0, revisions = 0, revised_changes = 0, final_changes = 0;
    explicit Sampler(InputProvider& source) : source(source) {}
    // After the worker's two reads the window can stay closed for many
    // ticks. Refresh only its pending hint. Keep the measured revision
    // for final_changes and never consume a disconnect as a commit here.
    bool refresh_stalled(int target, os::Pad& result) {
        host::pad_wire::Bytes packed{};
        return target == commits && previous == Phase::Revised &&
               read(target, Phase::Revised, result, packed);
    }
    bool poll(int target, Phase phase, os::Pad& result) {
        if ((phase != Phase::Early && phase != Phase::Revised && phase != Phase::Commit) ||
            target != commits || (phase == Phase::Early && previous != Phase::Commit) ||
            (phase == Phase::Revised && previous != Phase::Early)) return false;
        host::pad_wire::Bytes packed{};
        if (!read(target, phase, result, packed)) return false;
        if (phase == Phase::Early) ++early;
        if (phase == Phase::Revised) {
            ++revisions;
            if (last != packed) ++revised_changes;
        }
        if (phase == Phase::Commit) {
            ++commits;
            if (previous != Phase::Commit && last != packed) ++final_changes;
        }
        previous = phase;
        last = packed;
        return true;
    }
};
} // namespace launcher::io
