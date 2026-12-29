// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the native peer and transport at the prediction limit.
#include "../../net/driver_peer.h"
#include <cstdio>
#include <cstdlib>

namespace {
using host::pad_wire::Bytes;
using Packet = std::vector<uint8_t>;
constexpr int last = s4net::horizon + 2;
int frame_number, steps, restores;
void check(bool ok, int line) {
    if (!ok) { std::fprintf(stderr, "stall replay failed at line %d\n", line); std::exit(1); }
}
#define CHECK(expr) check((expr), __LINE__)
Bytes pad(uint32_t buttons) {
    os::Pad p{os::PadKind::GameCube};
    p.buttons = buttons;
    Bytes bytes{};
    CHECK(host::pad_wire::pack(p, bytes));
    return bytes;
}
}

namespace driver {
uint64_t frame() { return frame_number; }
void capture() {}
bool restore(uint64_t n) { ++restores; frame_number = int(n); return true; }
Step step(const Pads&) { ++steps; ++frame_number; return Step::Done; }
}

namespace {
void trust_cutoff(int seat) {
    frame_number = steps = restores = 0;
    s4net::DriverPeer peer(seat);
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(true);
    Packet wire, reply;
    auto deliver = [&] { CHECK(rx.on_message(wire.data(), wire.size(), 100, reply)); };
    auto advance = [&](int n) {
        CHECK(rx.commit(n, pad(0).data()));
        CHECK(peer.tick(rx, [](int, const driver::Pads&){}, [](int){}, [](int){}));
    };
    // Six incorrect button edges after the initial commit exhaust trust.
    for (int n = 1; n <= 7; ++n) {
        if (n > 1) {
            tx.build_sample(n, pad(os::PAD_A).data(), wire);
            deliver();
        }
        CHECK(tx.commit(n, pad(0).data()));
        tx.build_commit(n, wire);
        deliver();
        advance(n);
    }
    CHECK(rx.samples().ignored() && rx.samples().worse() == 6);
    tx.build_sample(8, pad(os::PAD_B).data(), wire);
    deliver();
    CHECK(rx.stats().samples_received == 6 && rx.stats().samples_ignored == 1);
    for (int n = 8; n < 8 + s4net::horizon; ++n) advance(n);
    CHECK(peer.confirmed() == 7 && !peer.counts().early);
    // The discarded hint was right. Its commit must still rewind all seven.
    CHECK(tx.commit(8, pad(os::PAD_B).data()));
    tx.build_commit(8, wire);
    deliver();
    advance(8 + s4net::horizon);
    CHECK(peer.confirmed() == 8 && restores == 1 && peer.counts().replayed == s4net::horizon);
}

void run(int seat, bool contradict, s4net::LateHints policy) {
    frame_number = steps = restores = 0;
    s4net::DriverPeer peer(seat, 0, policy);
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(true);
    std::array<uint32_t,last+1> seen{};
    int confirmed = 0;
    auto tick = [&] {
        auto begin = [&](int n, const driver::Pads& pads) {
            CHECK(n == frame_number + 1 && n <= last);
            seen[n] = pads.player[1-seat].buttons;
        };
        auto done = [&](int n) {
            CHECK(n == ++confirmed);
            CHECK(seen[n] == (n == 2 && contradict ? os::PAD_A : n == 3 ? os::PAD_B : 0));
        };
        CHECK(peer.tick(rx, begin, [](int){}, done));
    };
    auto deliver = [&](const Packet& wire) {
        Packet reply;
        CHECK(rx.on_message(wire.data(), wire.size(), 100, reply));
    };
    auto commit = [&](int n, uint32_t buttons) {
        CHECK(tx.commit(n, pad(buttons).data()));
        Packet wire;
        tx.build_commit(n, wire);
        deliver(wire);
    };
    auto hint = [&](uint32_t buttons) {
        Packet wire;
        tx.build_sample(3, pad(buttons).data(), wire);
        deliver(wire);
    };

    commit(1, 0);
    for (int n = 1; n < last; ++n) {
        CHECK(rx.commit(n, pad(0).data()));
        tick();
    }
    CHECK(confirmed == 1 && steps == last-1);
    CHECK(rx.commit(last, pad(0).data()));
    // A button press arrives while the eighth prediction cannot run.
    // It is revised twice before the second commit opens the window.
    for (uint32_t buttons : {uint32_t(os::PAD_A), 0u, uint32_t(os::PAD_B)}) {
        hint(buttons);
        tick();
        CHECK(!restores && steps == last-1 && confirmed == 1);
    }
    CHECK(peer.counts().stalls == 3 && rx.stats().samples_received == 3);
    commit(2, contradict ? os::PAD_A : 0);
    tick();
    // Run the latest hint even if the commit itself matched. Otherwise
    // roll back one frame further to include the authoritative edge.
    CHECK(restores == 1 && confirmed == 2 && frame_number == last);
    CHECK(peer.counts().replayed == s4net::horizon - int(!contradict));
    CHECK(seen[3] == os::PAD_B && seen[last] == os::PAD_B);
    commit(3, os::PAD_B);
    for (int n = 4; n <= last; ++n) commit(n, 0);
    tick();
    CHECK(confirmed == last && restores == 2 && peer.counts().stalls == 3);
}
}

int main() {
    for (int seat : {0,1}) trust_cutoff(seat);
    for (int seat : {0,1}) for (bool contradict : {false,true})
        for (auto policy : {s4net::LateHints::Immediate, s4net::LateHints::CoalesceLeftStick})
            run(seat, contradict, policy);
    std::puts("PASS stalled revisions, resume and authoritative drain on both seats and hint policies");
}
