// SPDX-License-Identifier: GPL-3.0-or-later
// No sockets, controller handles, title or wall clock. Production sampling,
// event latch, transport and rollback. Guest records the pads it received.
#include "../../net/driver_peer.h"
#include "../../host/input_events.h"
#include "../../launcher/session_input.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace s4net;
using launcher::io::Phase;
using Packet = std::vector<uint8_t>;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failure at %d: %s\n", __LINE__, #x); std::exit(1); } } while(0)
int head, published;
bool captured;
driver::Pads history[3];
Bytes wire(os::Pad pad) {
    Bytes bytes;
    CHECK(host::pad_wire::pack(pad, bytes));
    return bytes;
}
}
namespace driver {
uint64_t frame() { return head; }
void capture() { if (head == 1) captured = true; }
bool restore(uint64_t n) {
    CHECK(n == 1 && head == 2 && published == 1 && captured);
    --head;
    return true;
}
Step step(const Pads& pads) {
    CHECK(head < 2);
    history[++head] = pads;
    return Step::Done;
}
}

namespace {
enum Case { Normal, Disabled, Reordered, Batched, SameCommit, Held, AlreadyHeld, SamePrevious, Disconnected, Noise, ClockBack, Late, Toggle, Legacy };
struct Probe : launcher::io::InputProvider {
    Case mode;
    int sign;
    os::Pad released() const {
        if (mode == Disconnected) return {};
        return {os::PadKind::Pro, mode == Held ? os::PAD_A : 0u};
    }
    bool sample(int frame, Phase phase, os::Pad& pad) override {
        pad = {os::PadKind::Pro};
        if (frame == 0 && mode == AlreadyHeld) pad.buttons = os::PAD_A;
        if (frame == 1) {
            if (phase == Phase::Commit) pad = released();
            else {
                pad.buttons = os::PAD_A;
                pad.left_x = sign * (phase == Phase::Early ? .90f : mode == Noise ? -.29f : -.80f);
            }
        }
        return true;
    }
};
void run(int slot, Case mode, int sign) {
    head = published = 0;
    captured = false;
    Probe probe;
    probe.mode = mode;
    probe.sign = sign;
    launcher::io::Sampler sampler(probe);
    host::subframe::InputEvents events(1, 1-slot);
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(mode != Disabled);
    DriverPeer peer(slot);
    std::vector<Packet> packets;
    auto emit = [&](int target, const Bytes& b) {
        CHECK(target == 2);
        tx.build_sample(target, b.data(), packets.emplace_back());
        CHECK(packets.back().size() == mu_net::kSampleSize);
        return true;
    };
    auto receive = [&](const Packet& p, uint64_t now) {
        Packet reply;
        CHECK(rx.on_message(p.data(), p.size(), now, reply));
    };
    auto tick = [&] {
        CHECK(peer.tick(rx, [](int, const auto&){}, [](int){}, [&](int n) {
            CHECK(++published == n && rx.remote_latest() >= n);
            Bytes truth;
            CHECK(rx.remote_pad(n, truth.data()));
            CHECK(wire(history[n].player[1-slot]) == truth);
        }));
    };
    int serial = 0;
    auto commit = [&](int n, uint64_t now) {
        os::Pad pad;
        CHECK(sampler.poll(n-1, Phase::Commit, pad));
        CHECK(events.latch_read(n, pad, 1-slot, ++serial, now));
        CHECK(tx.commit(n, wire(pad).data()));
        CHECK(events.committed(n, wire(pad), true, emit));
        Packet p;
        tx.build_commit(now, p);
        return p;
    };
    auto local = wire({os::PadKind::GameCube});
    CHECK(rx.commit(1, local.data()));
    receive(commit(1, 1000), mode == SamePrevious ? 7000 : 1000);
    tick();
    CHECK(rx.commit(2, local.data()));
    os::Pad press, turn;
    CHECK(sampler.poll(1, Phase::Early, press));
    CHECK(events.arrived(1-slot, ++serial, 7000, press, emit) == host::subframe::Result::Sent);
    CHECK(sampler.poll(1, Phase::Revised, turn));
    CHECK(events.arrived(1-slot, ++serial, 13000, turn, emit) == host::subframe::Result::Sent);
    CHECK(packets.size() == 2 && sampler.revised_changes == 1);
    if (mode == Legacy)
        for (auto& p : packets) std::fill(p.begin()+15, p.begin()+19, 0); // unversioned
    if (mode == Reordered) std::swap(packets[0], packets[1]);
    receive(packets[0], 7000);
    tick();
    CHECK(head == 2 && published == 1 && rx.remote_latest() == 1);
    if (mode == Normal) CHECK(wire(history[2].player[1-slot]) == wire(press));
    if (mode != Late) {
        receive(packets[1], mode == Batched ? 7000 : 13000);
        if (mode == Normal) receive(packets[0], 14000); // stale duplicate
        if (mode == Toggle) { rx.set_accept_samples(false); rx.set_accept_samples(true); }
        tick();
        CHECK(published == 1);
        if (mode == Normal) CHECK(wire(history[2].player[1-slot]) == wire(turn));
    }
    const Packet fixed = commit(2, 17000);
    receive(fixed, mode == SameCommit ? 13000 : mode == ClockBack ? 12999 : 17000);
    if (mode == Late) receive(packets[1], 18000);
    receive(fixed, 20000); // redundant COMMIT cannot add a witness
    tick();
    CHECK(published == 2 && peer.confirmed() == 2 && head == 2);
    CHECK(wire(history[2].player[1-slot]) == wire(probe.released()));
    const auto& l = rx.stats().sample_lead;
    CHECK(l.gestures == unsigned(mode == Normal));
    CHECK(l.same_poll == unsigned(mode == SameCommit));
    CHECK(l.clock_errors == unsigned(mode == ClockBack));
    const bool early = mode != Disabled && mode != Toggle && mode != SameCommit && mode != ClockBack;
    CHECK(l.earlier == unsigned(early) && (l.max_us != 0) == early);
    if (mode == Normal) {
        CHECK(l.first_target == 2 && l.press_us == 10000 && l.turn_us == 4000 && l.max_us == 4000);
        CHECK(peer.counts().rewinds == 2 && peer.counts().first_early == 1 && peer.counts().introduced == 1);
    } else CHECK(!l.first_target && !l.press_us && !l.turn_us);
    rx.reset(16683, mu_net::kGameFrameSpan);
    rx.set_accept_samples(true);
    receive(packets.back(), 22000);
    CHECK(!l.earlier && !l.same_poll && !l.gestures && !l.max_us && rx.stats().other_game == 1);
}
}
int main() {
    {
        using namespace std::chrono_literals;
        const auto start = std::chrono::steady_clock::time_point{} + 1s;
        launcher::io::InputCadence c(start);
        CHECK(c.deadline(0) == start + 16683us);
        CHECK(c.deadline(59) == start + 1001000us);
        // A short hiccup must not drift the schedule or discard catch-up.
        CHECK(c.recover(0, start + 16682us) == start + 16683us && !c.rebases);
        const auto late = start + 3s;
        CHECK(c.recover(1, late) == late + 16683us && c.rebases == 1);
        CHECK(c.recover(2, late + 16683us) == late + 33367us && c.rebases == 1);
        CHECK(c.deadline(60) == late + 1001000us);
        const auto exact = c.deadline(61);
        CHECK(c.recover(61, exact) == exact + 16683us && c.rebases == 2);
        CHECK(c.deadline(120) == exact + 1001000us);
    }
    for (int size : {16, 60, 240, 241, 3360, 65535}) {
        std::vector<os::Pad> pads(size, os::Pad{os::PadKind::Pro, os::PAD_A, .25f});
        launcher::io::GestureInput input(pads);
        CHECK(input.valid());
        launcher::io::Sampler sample(input);
        os::Pad next{};
        CHECK(!input.sample(-1, Phase::Early, next) && !input.sample(size, Phase::Commit, next));
        const int step = size > 240 ? 80 : (size - 1) / 3;
        for (int i = 0; i < size; ++i) {
            const bool probe = size-i == step || size-i == step*2 || size-i == step*3;
            if (i) for (auto phase : {Phase::Early, Phase::Revised}) {
                CHECK(sample.poll(i, phase, next));
                CHECK(bool(next.buttons & os::PAD_X) == probe);
                if (probe) CHECK(phase == Phase::Early ? next.left_x > .8f : next.left_x < -.8f);
            }
            CHECK(sample.poll(i, Phase::Commit, next) && wire(next) == wire(pads[i]));
        }
        CHECK(sample.commits == size && sample.revised_changes == 3 && sample.final_changes == 3);
        pads[size-step-1].buttons |= os::PAD_X;
        CHECK(!input.valid());
        pads[size-step-1] = {os::PadKind::GamePad};
        CHECK(!input.valid());
    }
    CHECK(!launcher::io::GestureInput({}).valid());
    for (int slot : {0,1}) for (int sign : {-1,1})
        for (auto mode : {Normal,Disabled,Reordered,Batched,SameCommit,Held,AlreadyHeld,SamePrevious,Disconnected,Noise,ClockBack,Late,Toggle,Legacy})
            run(slot, mode, sign);
    std::puts("PASS 56 in-memory sample/commit cases, prediction revisions, confirmed release and rematch reset.");
}
