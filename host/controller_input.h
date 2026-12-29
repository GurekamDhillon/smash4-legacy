// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../launcher/session_input.h"
#include <chrono>
#include <mutex>
#include <optional>

namespace host {
// One instance per local device per match. Supply full reports, a serial
// increasing across reconnects and capture times on this clock. Periodic
// sources must report even when unchanged. Only Sampler polls this object.
class ControllerInput final : public launcher::io::InputProvider {
    using Phase = launcher::io::Phase;
public:
    static uint64_t now_us() {
        using namespace std::chrono;
        return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
    }
    enum class State { Waiting, Connected, Disconnected, Expired };
    enum class Delivery { Periodic, OnDemand };
    struct Poll {
        int frame = -1;
        Phase phase = Phase::Commit;
        uint64_t serial = 0, capture_us = 0, poll_us = 0;
        State state = State::Waiting;
    };
    using Clock = uint64_t (*)();
    explicit ControllerInput(Clock clock = now_us, Delivery mode = Delivery::Periodic)
        : now(clock), delivery(mode) {}

    // Explicit opt-in. A new physical source requires a fresh instance.
    bool bind(unsigned port, os::PadKind kind, uint64_t timeout_us) {
        std::lock_guard lock(mutex);
        if (!now || timeout || port >= 4 || !timeout_us ||
            (kind != os::PadKind::GameCube && kind != os::PadKind::Pro)) return false;
        physical = port;
        expected = kind;
        timeout = timeout_us;
        captured = now();
        return true;
    }
    bool report(unsigned port, uint64_t serial, uint64_t us, const os::Pad& pad) {
        std::lock_guard lock(mutex);
        pad_wire::Bytes check{};
        return port == physical && pad.kind == expected && pad_wire::pack(pad, check) &&
               accept(serial, us, pad);
    }
    bool disconnect(unsigned port, uint64_t serial, uint64_t us) {
        std::lock_guard lock(mutex);
        return port == physical && accept(serial, us, {});
    }
    bool adapter(uint64_t serial, uint64_t us, std::span<const uint8_t> data,
                 const AdapterCalibration& calibration) {
        std::lock_guard lock(mutex);
        os::Pad pad{};
        return expected == os::PadKind::GameCube &&
               decode_adapter(data.data(), data.size(), physical, calibration, pad) != AdapterStatus::Invalid &&
               accept(serial, us, pad);
    }
    bool sample(int frame, Phase phase, os::Pad& result) override {
        std::lock_guard lock(mutex);
        if (!timeout || frame < 0) return false;
        const auto t = now();
        if (t < captured) return false;
        if (latest.kind != os::PadKind::None && t - captured > timeout) {
            latest = {};
            state = State::Expired;
            release = State::Expired;
        }
        poll = {frame, phase, sequence, sequence ? captured : 0, t, release.value_or(state)};
        result = release ? os::Pad{} : latest;
        if (phase == Phase::Commit) release.reset();
        return true;
    }
    Poll last_poll() const {
        std::lock_guard lock(mutex);
        return poll;
    }
private:
    bool accept(uint64_t serial, uint64_t us, const os::Pad& pad) {
        if (!timeout || serial <= sequence || us < captured) return false;
        const uint64_t t = now();
        if (us > t || (pad.kind != os::PadKind::None && t - us > timeout)) return false;
        // A periodic source can miss its heartbeat during a stall. For an
        // on-demand device the same gap can simply mean no read was requested.
        // Both paths still reject stale reports and latch explicit disconnects.
        if (latest.kind != os::PadKind::None) {
            if (pad.kind == os::PadKind::None) release = State::Disconnected;
            else if (delivery == Delivery::Periodic && us - captured > timeout) release = State::Expired;
        }
        sequence = serial;
        captured = us;
        latest = pad;
        state = pad.kind == os::PadKind::None ? State::Disconnected : State::Connected;
        return true;
    }
    mutable std::mutex mutex;
    Clock now;
    const Delivery delivery;
    unsigned physical = 4;
    os::PadKind expected = os::PadKind::None;
    uint64_t sequence = 0, captured = 0, timeout = 0;
    os::Pad latest{};
    State state = State::Waiting;
    std::optional<State> release;
    Poll poll;
};
} // namespace host
