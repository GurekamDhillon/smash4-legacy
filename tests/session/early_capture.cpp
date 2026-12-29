// SPDX-License-Identifier: GPL-3.0-or-later
// No driver, real controller, display or network. Both deadlines are already due.
#include "../../host/early_capture.h"
#include "../../host/controller_input.h"
#include "../../host/input_events.h"
#include "../../launcher/session_input.h"
#include <cstdio>
#include <cstdlib>
#include <future>
#include <vector>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using host::EarlyCapture;
using host::pad_wire::Bytes;
using host::subframe::InputEvents;
using host::subframe::Result;
using launcher::io::Phase;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failure at %d\n", __LINE__); std::abort(); } } while (0)

Bytes wire(const os::Pad& pad) {
    Bytes b;
    CHECK(host::pad_wire::pack(pad, b));
    return b;
}

struct Device : launcher::io::InputProvider {
    bool sample(int frame, Phase phase, os::Pad& pad) override {
        pad = {os::PadKind::Pro};
        if (frame == 1) pad.buttons = phase == Phase::Early ? os::PAD_A : os::PAD_B;
        if (frame == 2) {
            if (phase == Phase::Early) pad = {};
            else pad.buttons = os::PAD_A;
        }
        return true;
    }
};

void during_replay() {
    Device device;
    launcher::io::Sampler sampler(device);
    InputEvents events(1, 0);
    uint64_t serial = 0;
    std::vector<std::pair<int,Bytes>> sent;
    auto send = [&](int frame, const Bytes& bytes) {
        sent.emplace_back(frame, bytes);
        return true;
    };
    const auto owner = std::this_thread::get_id();
    std::promise<void> delivered;
    auto signal = delivered.get_future();
    auto read = [&](int target, bool second) {
        CHECK(std::this_thread::get_id() != owner);
        os::Pad pad{};
        CHECK(sampler.poll(target, second ? Phase::Revised : Phase::Early, pad));
        ++serial;
        const auto result = events.arrived(0, serial, serial, pad, send);
        if (target == 1) {
            CHECK(result == Result::Sent);
            if (second) delivered.set_value();
        } else CHECK(result == Result::Quiet);
        return true;
    };
    EarlyCapture worker;
    auto commit = [&](bool open) {
        os::Pad pad{};
        CHECK(sampler.poll(sampler.commits, Phase::Commit, pad));
        ++serial;
        CHECK(events.latch_read(sampler.commits, pad, 0, serial, serial));
        CHECK(events.committed(sampler.commits, wire(pad), open, send));
    };
    const auto now = Clock::now();
    CHECK(worker.finish() && !worker.arm(1, now, now));
    CHECK(worker.start(read) && !worker.start(read));
    CHECK(!worker.arm(-1, now, now) && !worker.arm(1, now, now - 1ms));
    commit(true);
    CHECK(worker.arm(sampler.commits, now, now));
    // Simulate the owner stuck in replay. Both reports must arrive before
    // it reaches the next sampling point or calls finish.
    CHECK(signal.wait_for(5s) == std::future_status::ready);
    CHECK(!worker.arm(2, now, now));
    CHECK(worker.finish() && worker.finish());
    CHECK(sent.size() == 2 && sent[0].first == 2 && sent[1].first == 2);
    CHECK(sent[0].second == wire({os::PadKind::Pro, os::PAD_A}));
    CHECK(sent[1].second == wire({os::PadKind::Pro, os::PAD_B}));
    CHECK(!worker.arm(1, now, now));
    commit(false);
    CHECK(worker.arm(sampler.commits, now, now) && worker.finish());
    CHECK(sampler.commits == 2 && sampler.early == 2 && sampler.revisions == 2);
    CHECK(sent.size() == 2);
    // A full window defers sending, but the intervening disconnect still
    // occupies the next commit exactly once, then the reconnect is visible.
    events.resume(send);
    CHECK(sent.size() == 3 && sent.back().first == 3 && sent.back().second == Bytes{});
    os::Pad pad{};
    CHECK(events.latch(3, pad) && pad.kind == os::PadKind::None);
    CHECK(events.committed(3, wire(pad), true, send));
    CHECK(sent.size() == 4 && sent.back().first == 4);
    CHECK(events.latch(4, pad) && pad.kind == os::PadKind::Pro && pad.buttons == os::PAD_A);
}

void stalled_refresh(bool disconnect) {
    host::ControllerInput source([] { return uint64_t(0); }, host::ControllerInput::Delivery::OnDemand);
    CHECK(source.bind(0, os::PadKind::Pro, 100000));
    launcher::io::Sampler sampler(source);
    InputEvents events(1, 0);
    std::vector<std::pair<int,Bytes>> sent;
    auto send = [&](int frame, const Bytes& bytes) {
        sent.emplace_back(frame, bytes);
        return true;
    };
    uint64_t serial = 0;
    os::Pad pad{};
    auto commit = [&](bool open) {
        CHECK(sampler.poll(sampler.commits, Phase::Commit, pad));
        CHECK(events.latch_read(sampler.commits, pad, 0, ++serial, 0));
        CHECK(events.committed(sampler.commits, wire(pad), open, send));
    };
    auto refresh = [&] {
        CHECK(sampler.refresh_stalled(1, pad));
        CHECK(events.arrived(0, ++serial, 0, pad, send) == Result::Quiet);
    };
    CHECK(source.report(0, 1, 0, {os::PadKind::Pro}));
    commit(false);
    CHECK(!sampler.refresh_stalled(1, pad));
    CHECK(source.report(0, 2, 0, {os::PadKind::Pro, os::PAD_A, 1.f}));
    auto read = [&](int frame, bool second) {
        os::Pad value{};
        CHECK(sampler.poll(frame, second ? Phase::Revised : Phase::Early, value));
        return events.arrived(0, ++serial, 0, value, send) == Result::Quiet;
    };
    EarlyCapture worker;
    const auto now = Clock::now();
    CHECK(worker.start(read) && worker.arm(1, now, now) && worker.finish());
    CHECK(!sampler.refresh_stalled(0, pad) && !sampler.refresh_stalled(2, pad));
    refresh();
    CHECK(pad.buttons == os::PAD_A);
    if (disconnect) {
        CHECK(source.disconnect(0, 3, 0));
        refresh();
        CHECK(pad.kind == os::PadKind::None);
    }
    const os::Pad reversed{os::PadKind::Pro, os::PAD_B, -.776f};
    CHECK(source.report(0, 4, 0, reversed));
    refresh();
    if (disconnect) CHECK(pad.kind == os::PadKind::None);
    else CHECK(pad.buttons == os::PAD_B && pad.left_x == -.78f);
    CHECK(sampler.commits == 1 && sampler.early == 1 && sampler.revisions == 1);
    CHECK(!sampler.revised_changes && !sampler.final_changes && sent.empty());
    events.resume(send);
    CHECK(sent.size() == 1 && sent[0].first == 2);
    CHECK(sent[0].second == (disconnect ? Bytes{} : wire(reversed)));
    commit(true);
    CHECK(sampler.final_changes == 1 && !sampler.refresh_stalled(2, pad));
    if (disconnect) {
        CHECK(pad.kind == os::PadKind::None);
        commit(true);
    }
    CHECK(pad.buttons == os::PAD_B && pad.left_x == -.78f);
}

void errors_and_shutdown() {
    const auto now = Clock::now();
    for (bool throws : {false,true}) {
        int count = 0;
        auto fail = [&](int, bool second) {
            ++count;
            if (throws && second) throw 1;
            return throws;
        };
        EarlyCapture worker;
        CHECK(worker.start(fail) && worker.arm(1, now, now));
        CHECK(!worker.finish() && !worker.arm(2, now, now));
        CHECK(count == (throws ? 2 : 1));
    }
    int count = 0;
    std::promise<void> early;
    auto signal = early.get_future();
    auto read = [&](int, bool second) {
        ++count;
        CHECK(!second);
        early.set_value();
        return true;
    };
    {
        EarlyCapture worker;
        CHECK(worker.start(read) && worker.arm(1, now, now + 1h));
        CHECK(signal.wait_for(5s) == std::future_status::ready);
        // Early exit with a pending read must wake the timer and join.
    }
    CHECK(count == 1);
}
}

int main() {
    during_replay();
    stalled_refresh(false);
    stalled_refresh(true);
    errors_and_shutdown();
    std::puts("PASS early capture handoff, replay, stalled reversal, reconnect, cancellation and failure");
}
