// SPDX-License-Identifier: GPL-3.0-or-later
// Bind one physical input source per match. No USB claim, polling loop or
// clock extrapolation. The device owner must stop callbacks before teardown.
#pragma once
#include "subframe.h"
#include "driver_pad.h"
#include "gc_report.h"
#include <mutex>

namespace host::subframe {
// The device thread may submit a report while the game is replaying. Only
// the game thread latches observations and publishes the commit boundary.
class InputEvents {
    std::mutex mutex_;
    Stream stream_;
    const uint32_t game_;
    const unsigned port_;
    int frame_ = 0;
    uint64_t serial_ = 0, us_ = 0, taken_ = 0;
    Bytes latest_{}, fixed_{};
    // A disconnect can be followed by a reconnect before the next latch,
    // especially when the prediction window is full. Commit the release
    // once, retaining the newest connected report for the following frame.
    uint64_t release_serial_ = 0, release_us_ = 0;
    bool pending_ = false, open_ = false;
    void record(uint64_t serial, uint64_t us, const Bytes& bytes) {
        // Only a previously latched controller needs a release. A device
        // that appeared and vanished between two neutral ticks never played.
        if (!release_serial_ && bytes == Bytes{} && fixed_ != Bytes{} && latest_ != Bytes{}) {
            release_serial_ = serial;
            release_us_ = us;
        }
        serial_ = serial;
        us_ = us;
        latest_ = bytes;
    }
    template<class Send>
    Result forward(Send send) {
        if (release_serial_)
            return stream_.observe({game_, frame_ + 1, release_serial_, release_us_}, Bytes{}, send);
        return stream_.observe({game_, frame_ + 1, serial_, us_}, latest_, send);
    }
public:
    InputEvents(uint32_t game, unsigned port) : game_(game), port_(port) {}
    template<class Send>
    Result arrived(unsigned port, uint64_t serial, uint64_t us, const os::Pad& pad, Send send) {
        Bytes bytes;
        if (port != port_ || !pad_wire::pack(pad, bytes)) return Result::Invalid;
        std::lock_guard lock(mutex_);
        if (serial <= serial_ || us < us_) return Result::Stale;
        record(serial, us, bytes);
        // Later reports are fresh, but the queued release already owns
        // this target. Do not resubmit its serial as a stale revision.
        if (release_serial_ && serial != release_serial_) return Result::Quiet;
        return open_ && !pending_ ? forward(send) : Result::Quiet;
    }
    template<class Send>
    Result adapter(uint64_t serial, uint64_t us, const uint8_t* data, size_t count,
                   const AdapterCalibration& cal, Send send) {
        os::Pad pad{};
        if (decode_adapter(data, count, port_, cal, pad) == AdapterStatus::Invalid)
            return Result::Invalid;
        // A disconnect is a neutral release, never a different occupied port.
        return arrived(port_, serial, us, pad, send);
    }
    // Boundary A: late read. Subsequent callbacks belong to the next tick
    // even if the host has not sent this one yet.
    // Optionally return provenance under the same lock as the canonical pad.
    // A newer callback must never replace the timestamp of a latched frame.
    bool latch(int target, os::Pad& pad, Report* capture = nullptr) {
        std::lock_guard lock(mutex_);
        return latch_locked(target, pad, capture);
    }
    // On-demand reads and callbacks share the capture serial and clock.
    // An old queued callback cannot resurrect a press after a final release.
    bool latch_read(int target, os::Pad& pad, unsigned port, uint64_t serial, uint64_t us, Report* capture = nullptr) {
        std::lock_guard lock(mutex_);
        Bytes bytes;
        if (pending_ || target != frame_ + 1 || port != port_ || serial <= serial_ ||
            us < us_ || !pad_wire::pack(pad, bytes)) return false;
        record(serial, us, bytes);
        return latch_locked(target, pad, capture);
    }
private:
    bool latch_locked(int target, os::Pad& pad, Report* capture) {
        if (pending_ || target != frame_ + 1 || !serial_) return false;
        fixed_ = release_serial_ ? Bytes{} : latest_;
        if (!pad_wire::unpack(fixed_, pad)) return false;
        taken_ = release_serial_ ? release_serial_ : serial_;
        if (capture) *capture = {game_, target, taken_, release_serial_ ? release_us_ : us_};
        release_serial_ = 0;
        pending_ = true;
        return true;
    }
public:
    bool matches(const Bytes& value) {
        std::lock_guard lock(mutex_);
        return pending_ && fixed_ == value;
    }
    // Boundary B: the canonical pad has left the session. Release the newest
    // interim change immediately, before stepping or replaying any game code.
    template<class Send>
    bool committed(int frame, const Bytes& bytes, bool accept, Send send) {
        std::lock_guard lock(mutex_);
        if (!pending_ || bytes != fixed_ || !stream_.committed(game_, frame, bytes)) return false;
        pending_ = false;
        open_ = accept;
        frame_ = frame;
        if (open_ && serial_ != taken_) forward(send);
        return true;
    }
    template<class Send>
    void resume(Send send) {
        std::lock_guard lock(mutex_);
        if (frame_ && !open_ && !pending_) {
            open_ = true;
            if (serial_ != taken_) forward(send);
        }
    }
};
} // namespace host::subframe
