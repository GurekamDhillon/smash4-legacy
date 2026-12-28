// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../host/input_events.h"
#include "../../net/input_transport.h"
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace host::subframe;
static void check(bool ok, int line) {
    if (!ok) { std::fprintf(stderr, "FAILED subframe line %d\n", line); std::exit(1); }
}
#define TEST(x) check((x), __LINE__)
static Bytes wire(Values value) {
    Bytes bytes{};
    TEST(encode(value, bytes));
    return bytes;
}

static void adapter_events() {
    InputEvents input(1, 2);
    const host::AdapterCalibration calibration{
        {128,128,128,128,0,0}, {100,100,100,100}, {100,100,100,100,100,100}};
    std::array<uint8_t,37> raw{0x21};
    raw[1] = raw[19] = 0x10;
    raw[2] = 2; // A different occupied port must never be substituted.
    for (int n = 22; n < 26; ++n) raw[n] = 128;
    std::vector<std::pair<int,Bytes>> sent;
    auto send = [&](int n, const Bytes& bytes) { sent.emplace_back(n,bytes); return true; };
    auto usb = [&](uint64_t serial) {
        return input.adapter(serial, serial * 500, raw.data(), raw.size(), calibration, send);
    };
    os::Pad pad{};
    Report capture{};
    TEST(!input.latch(1, pad, &capture) && capture.serial == 0);
    TEST(input.arrived(0, 1, 1, pad, send) == Result::Invalid);
    TEST(usb(1) == Result::Quiet && input.latch(1, pad, &capture) && !pad.buttons);
    TEST(!input.latch(1, pad) && input.matches(wire({3})));
    raw[20] = 1;
    TEST(usb(2) == Result::Quiet && !input.matches(wire({3,1})));
    TEST(capture.game == 1 && capture.target == 1 && capture.serial == 1 && capture.us == 500);
    TEST(input.committed(1, wire({3}), true, send));
    TEST(sent.size() == 1 && sent[0].first == 2 && sent[0].second == wire({3,1}));
    // An arrival on the producer thread during replay is immediately visible.
    std::thread callback([&] {
        raw[20] = 0;
        TEST(usb(3) == Result::Sent && usb(2) == Result::Stale);
    });
    callback.join();
    TEST(sent.size() == 2 && sent.back().first == 2 && sent.back().second == wire({3}));
    TEST(input.latch(2, pad, &capture) && !pad.buttons);
    TEST(capture.target == 2 && capture.serial == 3 && capture.us == 1500);
    TEST(input.committed(2, wire({3}), false, send));
    raw[19] = 0;
    TEST(usb(4) == Result::Quiet);
    input.resume(send);
    TEST(sent.size() == 3 && sent.back().first == 3 && sent.back().second == Bytes{});
    TEST(input.latch(3, pad) && pad.kind == os::PadKind::None);
    TEST(input.committed(3, Bytes{}, true, send));
    raw[19] = 0x10;
    TEST(usb(5) == Result::Sent);
    raw[0] = 0;
    TEST(usb(6) == Result::Invalid && sent.size() == 4);
    os::Pad release{os::PadKind::GameCube}, press{os::PadKind::GameCube,os::PAD_A};
    TEST(input.latch_read(4, release, 2, 8, 4000, &capture));
    TEST(!input.latch_read(4, press, 2, 9, 4500, &capture));
    TEST(capture.target == 4 && capture.serial == 8 && capture.us == 4000);
    TEST(input.arrived(2, 7, 3500, press, send) == Result::Stale);
    TEST(input.committed(4, wire({3}), true, send));
    TEST(input.arrived(2, 9, 3600, press, send) == Result::Stale);
    TEST(input.latch(5, pad) && !pad.buttons && sent.size() == 4);
}

int main() {
    adapter_events();
    Stream sender;
    mu_net::InputTransport a, b;
    a.reset(16683);
    b.reset(16683);
    b.set_accept_samples(true);
    using Packet = std::vector<uint8_t>;
    std::vector<Packet> packets;
    auto send = [&](int n, const Bytes& pad) {
        a.build_sample(n, pad.data(), packets.emplace_back());
        return !packets.back().empty();
    };
    auto deliver = [&](const Packet& packet, uint64_t us) {
        Packet ack;
        TEST(b.on_message(packet.data(), packet.size(), us, ack));
    };
    const auto neutral = wire({3}), down = wire({3, 1});
    TEST(sender.observe({1,1,1,0}, down, send) == Result::Stale);
    TEST(sender.committed(1, 1, neutral));
    TEST(a.commit(1, neutral.data()));
    Packet authority;
    a.build_commit(1, authority);
    deliver(authority, 1);
    TEST(sender.observe({1,2,1,200}, down, send) == Result::Sent);
    TEST(sender.observe({1,2,1,201}, neutral, send) == Result::Stale);
    TEST(sender.observe({1,2,2,199}, neutral, send) == Result::Stale);
    TEST(sender.observe({1,2,2,201}, neutral, send) == Result::Sent);
    TEST(sender.observe({1,2,3,201}, neutral, send) == Result::Quiet);
    TEST(packets.size() == 2);
    deliver(packets[1], 211);
    deliver(packets[0], 215);
    deliver(packets[1], 230);
    const auto* sample = b.samples().best(2, 1);
    TEST(sample && !std::memcmp(neutral.data(), sample->pad, size));
    TEST(b.remote_latest() == 1 && b.stats().samples_ignored == 2);
    TEST(a.commit(2, down.data()));
    a.build_commit(300, authority);
    deliver(authority, 330);
    Bytes actual;
    TEST(b.remote_pad(2, actual.data()) && actual == down);
    TEST(!sender.committed(1, 3, down) && sender.committed(1, 2, down));
    TEST(sender.observe({1,2,4,400}, neutral, send) == Result::Stale);
    TEST(sender.observe({2,3,4,400}, neutral, send) == Result::Stale);
    TEST(sender.observe({1,3,4,400}, neutral, [](int,const Bytes&){return false;}) == Result::Unavailable);
    TEST(sender.observe({1,3,5,401}, neutral, send) == Result::Sent);
    TEST(sender.observe({1,3,6,402}, wire({0}), send) == Result::Sent);
    TEST(sender.observe({1,3,7,403}, neutral, send) == Result::Sent);
    TEST(sender.committed(1, 3, neutral));
    TEST(sender.observe({1,4,8,405}, wire({3,0,{1}}), send) == Result::Quiet);
    TEST(sender.observe({1,4,9,406}, wire({3,0,{81}}), send) == Result::Sent);
    TEST(sender.observe({1,4,10,410}, wire({3,0,{83}}), send) == Result::Quiet);
    TEST(sender.observe({1,4,11,2406}, wire({3,0,{83}}), send) == Result::Sent);
    TEST(sender.observe({1,4,12,2407}, wire({3,0,{-83}}), send) == Result::Sent);
    TEST(sender.observe({1,4,13,2408}, neutral, send) == Result::Sent);
    TEST(sender.observe({1,4,14,2409}, wire({3,0,{}, {31}}), send) == Result::Sent);
    TEST(sender.observe({1,4,15,2410}, wire({3,0,{}, {30}}), send) == Result::Sent);
    TEST(crossed({3,0,{49,49}}, {3,0,{50,49}}));
    TEST(crossed({3,16,{0,-63}}, {3,16,{0,-66}}));
    TEST(crossed({3,0,{0,0,0,66}}, {3,0,{0,0,0,65}}));
    Stream small;
    TEST(small.committed(1,1,wire({3,0,{40}})));
    for (uint64_t n = 1; n <= 4; ++n) {
        auto result = small.observe({1,2,n,n*4000}, wire({3,0,{40+int(n)}}), send);
        TEST(result == (n <= 3 ? Result::Sent : Result::Quiet));
    }
    TEST(small.observe({1,2,5,16001}, down, send) == Result::Sent);
    for (uint64_t n=6; n<=55; ++n)
        TEST(small.observe({1,2,n,16001+n*2000}, wire({3,1,{1+int(n%2)}}), send) == Result::Quiet);
    for (int b = 0; b < 17; ++b) {
        Values pressed{3, 1u << b};
        TEST(crossed({3}, pressed) && crossed(pressed, {3}));
    }
    // Variable frame lengths, stalls, reconnected devices, duplicate callbacks.
    // Advance both transports. With no remote commits a sample more than
    // one prediction horizon plus maximum input delay ahead must be refused.
    Packet blocked;
    a.build_sample(mu_net::kRollbackHorizon + mu_net::kMaxInputDelay + 2, neutral.data(), blocked);
    TEST(blocked.empty());
    TEST(a.commit(3, neutral.data()));
    for (int i=1; i<=3; ++i) TEST(b.commit(i, neutral.data()));
    packets.clear();
    uint64_t serial = 15, now = 3000;
    for (int frame = 4; frame < 10004; ++frame) {
        TEST(sender.committed(1, frame, neutral));
        now += (frame % 3 == 0 ? 11000 : 18000) + (frame % 137 == 0 ? 80000 : 0);
        TEST(a.commit(frame, neutral.data()) && b.commit(frame, neutral.data()));
        a.build_commit(now, authority);
        deliver(authority, now);
        b.build_commit(now, authority);
        Packet reply;
        TEST(a.on_message(authority.data(), authority.size(), now, reply));
        TEST(a.remote_latest() == frame && b.remote_latest() == frame);
        a.set_floor(frame);
        b.set_floor(frame);
        TEST(sender.observe({1,frame,serial+1,now}, down, send) == Result::Stale);
        TEST(sender.observe({1,frame+1,++serial,now}, down, send) == Result::Sent);
        TEST(sender.observe({1,frame+1,++serial,now+1}, neutral, send) == Result::Sent);
        TEST(sender.observe({1,frame+1,serial,now+2}, down, send) == Result::Stale);
        TEST(packets.size() == 2);
        deliver(packets[1], now+2);
        deliver(packets[0], now+3);
        const auto* final = b.samples().best(frame+1,frame);
        TEST(final && !std::memcmp(neutral.data(), final->pad, size));
        TEST(b.remote_latest() == frame);
        packets.clear();
    }
    std::puts("PASS subframe edges, revisions, confirmation, 10000 variable-duration input windows");
}
