// SPDX-License-Identifier: GPL-3.0-or-later
// One device-thread read feeds both independently sampled local seats.
#pragma once
#include "gc_usb.h"
#include "controller_input.h"

namespace host::gc_usb {
template<class Api = Libusb>
class Inputs {
    Reader<Api>& reader;
    ControllerInput::Clock now;
    static_assert(driver::PLAYERS == 2);
    static constexpr unsigned unbound = Calibration{}.size();
    ControllerInput seats[driver::PLAYERS];
    unsigned ports[driver::PLAYERS] = {unbound, unbound};
    uint64_t serial = 0;
    uint64_t generation = 0;
    bool started = false;
public:
    explicit Inputs(Reader<Api>& source, ControllerInput::Clock clock = ControllerInput::now_us)
        : reader(source), now(clock), seats{ControllerInput(clock), ControllerInput(clock)} {}

    // Configure on the owner thread before starting capture. Never promote
    // another occupied adapter port into a disconnected player's seat.
    launcher::io::InputProvider* bind(unsigned seat, unsigned port, uint64_t expiry_us) {
        if (started || seat >= driver::PLAYERS || port >= unbound || ports[seat] != unbound ||
            ports[1 - seat] == port ||
            !seats[seat].bind(port, os::PadKind::GameCube, expiry_us)) return nullptr;
        ports[seat] = port;
        return &seats[seat];
    }

    // Device thread only. Sampler consumes the latest report without ever
    // waiting for a USB transfer. A clean timeout must not renew the timestamp.
    Result capture(const Calibration& cal, unsigned timeout_ms = 2) {
        if (ports[0] == unbound && ports[1] == unbound) return Result::InvalidArgument;
        // The owner may close and reopen the adapter between two captures.
        // Latch a release before waiting for a possibly identical report or
        // a timeout. Repeated reads in the same session never create edges.
        if (started && generation != reader.generation()) {
            const auto stamp = now();
            ++serial;
            bool accepted = true;
            for (unsigned i = 0; i < driver::PLAYERS; ++i)
                if (ports[i] != unbound && !seats[i].disconnect(ports[i],serial,stamp))
                    accepted = false;
            if (!accepted) return Result::RejectedSample;
        }
        generation = reader.generation();
        started = true;
        Snapshot data;
        const auto result = reader.read(cal, data, timeout_ms);
        if (result == Result::Timeout) return result;
        const auto stamp = now();
        ++serial;
        bool accepted = true;
        for (unsigned i = 0; i < driver::PLAYERS; ++i) {
            const auto p = ports[i];
            if (p == unbound) continue;
            // A bad report, invalid calibration or detached reader releases
            // both seats. Never reuse stale presses after an acquisition error.
            const bool connected = result == Result::Ok && data.status[p] == AdapterStatus::Connected;
            const bool ok = connected ? seats[i].report(p, serial, stamp, data.pads[p])
                                      : seats[i].disconnect(p, serial, stamp);
            if (!ok) accepted = false;
        }
        return !accepted && result == Result::Ok ? Result::RejectedSample : result;
    }
};
} // namespace host::gc_usb
