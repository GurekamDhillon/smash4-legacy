// SPDX-License-Identifier: GPL-3.0-or-later
// The native match loop. Called once per display tick from the simulation thread.
// The host retains device ownership. Only a finalized frame can reach its audio queue.
#pragma once
#include "driver_peer.h"
#include "rollback_session.h"
#include "../host/confirmed_audio.h"

namespace s4net {
struct Completed {
    int number = 0;
    uint32_t pictures = 0;
    driver::Hashes hashes{};

    // A short equality check for the existing COMMIT field. Zero means absent.
    uint32_t check() const {
        uint32_t h = 2166136261u;
        for (auto x : {uint64_t(number), uint64_t(pictures), hashes.memory, hashes.threads, hashes.drawn, hashes.heard}) {
            h = (h ^ uint32_t(x)) * 16777619u;
            h = (h ^ uint32_t(x >> 32)) * 16777619u;
        }
        return h ? h : 1;
    }
};

class DriverMatch {
    mu_net::RollbackSession& session;
    DriverPeer peer;
    host::ConfirmedAudio audio;
    mu_net::InputTransport inputs;
    std::array<Completed, horizon + 2> frames{};
    uint32_t last_check = 0;
    int submitted = 0, advertised = 0;
    bool ready = false;
public:
    DriverMatch(mu_net::RollbackSession& session, int local_slot) : session(session), peer(local_slot) {}
    bool start() {
        if (ready || session.state() != mu_net::SessionState::Ready || driver::frame() ||
            session.descriptor().input_delay != 0 || !audio.install()) return false;
        ready = true;
        return true;
    }
    int confirmed() const { return peer.confirmed(); }
    int local() const { return submitted; }
    int acknowledged() const { return inputs.peer_ack(); }
    bool synced() const {
        return submitted > 0 && advertised == submitted && confirmed() == submitted && acknowledged() == submitted &&
               inputs.remote_latest() == submitted && inputs.remote_checksum_frame() == submitted &&
               inputs.remote_checksum() == last_check;
    }
    const Counters& counts() const { return peer.counts(); }
    // Limit sampled input lead as well as speculative gameplay. A slow or
    // suspended peer cannot accumulate an unbounded queue of stale local pads.
    bool can_sample() const { return ready && submitted - confirmed() < horizon + 1; }
    bool provisional(const os::Pad& pad) {
        Bytes bytes;
        if (!can_sample() || !session.peer_takes_early_pads() || !host::pad_wire::pack(pad, bytes)) return false;
        session.send_early_pad(submitted + 1, bytes.data());
        return true;
    }
    template<class Observe, class Play>
    bool advance(const os::Pad* pad, Observe observe, Play play) {
        Bytes bytes;
        if (!ready || (pad && (!can_sample() || !host::pad_wire::pack(*pad, bytes)))) return false;
        if (!session.driver_exchange(submitted + int(pad != nullptr), pad ? bytes.data() : nullptr,
                                     confirmed(), last_check, inputs)) return ready = false;
        advertised = confirmed();
        if (pad) ++submitted;
        auto begin = [&](int n) { if (!audio.begin(n)) ready = false; };
        auto record = [&](int n) {
            if (!audio.finish()) ready = false;
            frames[n % frames.size()] = {n, driver::pictures(), driver::hashes()};
        };
        auto publish = [&](int n) {
            const auto& frame = frames[n % frames.size()];
            if (!ready || frame.number != n || !audio.publish(n, play)) { ready = false; return; }
            last_check = frame.check();
            observe(frame);
        };
        if (!peer.tick(inputs, begin, record, publish)) ready = false;
        return ready;
    }
};
} // namespace s4net
