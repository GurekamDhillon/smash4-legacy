// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../host/input_events.h"
#include "../../game/shield.h"
#include "../../game/ground_motion.h"
#include "../../game/ground_evade.h"
#include "../../game/ledge.h"
#include "../../game/power_shield.h"
#include "../../game/tech_contact.h"
#include "../../game/techniques.h"
#include "../../net/input_transport.h"
#include <cmath>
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

static void stalled_reconnect() {
    // A controller briefly seen during setup never owned a committed
    // frame. It must not delay the first real input by a tick.
    {
        InputEvents input(1, 0);
        const os::Pad held{os::PadKind::GameCube,os::PAD_A};
        auto send = [](int, const Bytes&) { return true; };
        os::Pad pad{};
        Report capture{};
        TEST(input.arrived(0, 1, 100, held, send) == Result::Quiet);
        TEST(input.arrived(0, 2, 200, {}, send) == Result::Quiet);
        TEST(input.arrived(0, 3, 300, held, send) == Result::Quiet);
        TEST(input.latch(1, pad, &capture) && pad.buttons == os::PAD_A && capture.serial == 3);
    }
    for (bool read : {false, true}) {
        InputEvents input(1, 0);
        const os::Pad held{os::PadKind::GameCube,os::PAD_A};
        const auto pressed = wire({3, os::PAD_A});
        std::vector<std::pair<int,Bytes>> sent;
        auto send = [&](int n, const Bytes& b) { sent.emplace_back(n,b); return true; };
        os::Pad pad{};
        Report capture{};
        TEST(input.arrived(0, 1, 100, held, send) == Result::Quiet);
        TEST(input.latch(1, pad) && input.committed(1, pressed, false, send));
        TEST(input.arrived(0, 2, 200, {}, send) == Result::Quiet);
        TEST(input.arrived(0, 3, 300, held, send) == Result::Quiet);
        input.resume(send);
        TEST(sent.size() == 1 && sent[0].first == 2 && sent[0].second == Bytes{});
        TEST(input.arrived(0, 4, 400, held, send) == Result::Quiet);
        pad = held;
        TEST(read ? input.latch_read(2, pad, 0, 5, 500, &capture) : input.latch(2, pad, &capture));
        TEST(pad.kind == os::PadKind::None && capture.serial == 2 && capture.us == 200);
        TEST(input.committed(2, Bytes{}, true, send));
        TEST(sent.size() == 2 && sent[1].first == 3 && sent[1].second == pressed);
        TEST(input.latch(3, pad, &capture) && pad.buttons == os::PAD_A);
        TEST(capture.serial == (read ? 5 : 4) && input.committed(3, pressed, true, send));
    }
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

// During the button's first tick a one-step revision can introduce or
// remove the transverse velocity. Once held, the same noise stays quiet.
static void cardinal_revisions() {
    int cases = 0;
    for (int along : {0,1}) for (int sign : {-1,1}) for (int n=24; n<=100; ++n) {
        Stream stream;
        Values value{3};
        value.axes[along]=sign*n;
        TEST(stream.committed(1,1,wire(value)));
        value.buttons=os::PAD_R;
        int sent=0;
        auto emit=[&](int target, const Bytes& pad) {
            TEST(target==2 && pad==wire(value));
            ++sent;
            return true;
        };
        TEST(stream.observe({1,2,1,1},wire(value),emit)==Result::Sent);
        uint64_t serial=1;
        for (int across : {1,0,-1,1,-1,0}) {
            value.axes[1-along]=across;
            ++serial;
            TEST(stream.observe({1,2,serial,serial},wire(value),emit)==
                 (n>=25 ? Result::Sent : Result::Quiet));
        }
        TEST(sent==(n>=25 ? 7 : 1));
        TEST(stream.committed(1,2,wire(value)));
        value.axes[1-along]=1;
        TEST(stream.observe({1,3,8,8},wire(value),emit)==Result::Quiet);
        ++cases;
    }
    std::printf("PASS %d cardinal dodge and neutral revisions\n",cases);
}

// Fresh downward dodge with the stick crossing centre in either direction.
static void dodge_revisions() {
    using namespace gameplay;
    Rules rules{};
    rules.air_dodge_speed = 3.1f;
    rules.air_dodge_landing_lag = 10.f;
    int cases = 0;
    for (auto origin : {DodgeOrigin::JumpTakeoff, DodgeOrigin::Airborne})
    for (auto button : {os::PAD_L, os::PAD_R, os::PAD_ZR})
    for (int y = -100; y <= -25; ++y) {
        auto land = [&](int x) {
            AirDodgeSlide slide;
            TEST(slide.begin(rules,origin,true,true,x / 100.f,y / 100.f));
            return slide.contact(rules,DodgeContact::LandFloor);
        };
        TEST(land(0).kind == DodgeLanding::Special);
        TEST(land(1).kind == (origin == DodgeOrigin::JumpTakeoff ? DodgeLanding::Wavedash
                                                               : DodgeLanding::Waveland));
        TEST(land(1).ground_speed > 0 && land(-1).ground_speed < 0);
        Stream stream;
        const auto prior = wire({3,0,{0,y}});
        TEST(stream.committed(1,1,prior));
        mu_net::InputTransport local, remote;
        local.reset(16683);
        remote.reset(16683);
        remote.set_accept_samples(true);
        using Packet = std::vector<uint8_t>;
        Packet ack, packet, previous;
        TEST(local.commit(1, prior.data()));
        local.build_commit(1, packet);
        TEST(remote.on_message(packet.data(), packet.size(), 1, ack));
        uint64_t serial = 0;
        Bytes sent{};
        auto emit = [&](int n, const Bytes& pad) {
            TEST(n == 2);
            sent = pad;
            local.build_sample(n, pad.data(), packet);
            return !packet.empty();
        };
        for (int x : {0,1,-1,0,-1,1,0}) {
            const auto pad = wire({3,button,{x,y}});
            ++serial;
            TEST(stream.observe({1,2,serial,serial},pad,emit) == Result::Sent);
            TEST(sent == pad);
            TEST(remote.on_message(packet.data(), packet.size(), serial*2, ack));
            if (!previous.empty())
                TEST(remote.on_message(previous.data(), previous.size(), serial*2+1, ack));
            const auto* best = remote.samples().best(2, 1);
            TEST(best && !std::memcmp(best->pad, pad.data(), size));
            TEST(remote.remote_latest() == 1);
            previous = packet;
        }
        TEST(stream.committed(1,2,sent));
        TEST(stream.observe({1,3,8,8},wire({3,button,{1,y}}),emit) == Result::Quiet);
        ++cases;
    }
    std::printf("PASS %d downward dodge revisions and held-button noise checks\n", cases);
}

// The receiver needs to see a one-step revision, not just the first
// provisional input. Start each trial from a button edge to arm the
// two-millisecond throttle, then move only one unit a microsecond later.
static void combat_edges() {
    using namespace gameplay;
    auto check_edge = [](Values a, Values b) {
        TEST(crossed(a,b) && crossed(b,a));
        Stream stream;
        auto before = a;
        before.buttons = os::PAD_A;
        TEST(stream.committed(1,1,wire(before)));
        std::vector<Bytes> sent;
        auto emit = [&](int target, const Bytes& pad) {
            TEST(target == 2);
            sent.push_back(pad);
            return true;
        };
        TEST(stream.observe({1,2,1,100},wire(a),emit) == Result::Sent);
        TEST(stream.observe({1,2,2,101},wire(b),emit) == Result::Sent);
        TEST(stream.observe({1,2,3,102},wire(a),emit) == Result::Sent);
        TEST(sent.size() == 3 && sent[0] == wire(a) && sent[1] == wire(b) && sent[2] == wire(a));
    };
    Parameters p{};
    p.ground_friction = .1f;
    p.dash_initial_velocity = p.dash_max_velocity = 2;
    p.dash_accel_mul = .2f;
    const ground::Snapshot dash{ground::Action::Dash,1,2,1,ground::Check::Run};
    const ground::Snapshot run{ground::Action::Run,1,2,1,ground::Check::Brake};
    TEST(ground::valid(p,dash) && ground::valid(p,run));
    int floor = 0, motion = 0, attack = 0, rolls = 0, triggers = 0;
    for (int facing : {-1,1}) {
        for (int x = -100; x < 100; ++x) {
            auto tech_at = [&](float v) {
                return tech::decide({0,255,255},{tech::Surface::Floor},facing,v,0).action;
            };
            auto move_at = [&](float v) {
                return std::pair{ground::step(p,dash,1,v,facing).transition,
                                 ground::step(p,run,1,v,facing).transition};
            };
            auto ledge_at = [&](float v) {
                ledge::Wait wait{10};
                ledge::Input input{0,facing,false,false,false,false};
                input.secondary.y = v;
                return ledge::choose(wait,input)->action;
            };
            if (tech_at(x/100.f) != tech_at((x+1)/100.f)) {
                ++floor;
                check_edge({3,0,{x}},{3,0,{x+1}});
            }
            if (move_at(x/100.f) != move_at((x+1)/100.f)) {
                ++motion;
                check_edge({3,0,{x}},{3,0,{x+1}});
            }
            if (ledge_at(x/100.f) != ledge_at((x+1)/100.f)) {
                ++attack;
                check_edge({3,0,{0,0,0,x}},{3,0,{0,0,0,x+1}});
            }
            for (int y = -100; y <= 100; ++y) {
                auto evade_at = [&](float v) {
                    return evade::select({evade::Window::Guard},facing,0,0,v,y/100.f);
                };
                if (evade_at(x/100.f) != evade_at((x+1)/100.f)) {
                    ++rolls;
                    check_edge({3,0,{0,0,x,y}},{3,0,{0,0,x+1,y}});
                }
            }
        }
    }
    for (int i = 0; i < 2; ++i) for (int n = 0; n < 100; ++n) {
        auto age = [](int level) { return shield::next_trigger_age(shield::trigger_inactive,0,level/100.f); };
        if (age(n) == age(n+1)) continue;
        Values a{3}, b{3};
        a.triggers[i] = n;
        b.triggers[i] = n+1;
        check_edge(a,b);
        ++triggers;
    }
    TEST(floor == 4 && motion == 4 && attack == 2 && rolls == 680 && triggers == 2);
    TEST(!crossed({3,0,{18}}, {3,0,{19}}));
    TEST(!crossed({3,0,{63}}, {3,0,{64}}));
    TEST(!crossed({3,0,{0,0,68,70}}, {3,0,{0,0,69,70}}));
    TEST(!crossed({3,0,{}, {25}}, {3,0,{}, {26}}));
    std::puts("PASS 692 floor tech, run/brake, ledge, guard and trigger decision transitions");
}

// A normal analog refinement would wait 2 ms after an edge. A change
// crossing a gameplay decision must be eligible even one microsecond later.
static void decision_edges() {
    using namespace gameplay;
    auto send_now = [](Values before, Values after) {
        Stream s;
        std::vector<Bytes> sent;
        auto emit = [&](int frame, const Bytes& b) {
            TEST(frame == 2);
            sent.push_back(b);
            return true;
        };
        TEST(s.committed(1, 1, wire({3})));
        TEST(s.observe({1, 2, 1, 100}, wire(before), emit) == Result::Sent);
        TEST(s.observe({1, 2, 2, 101}, wire(after), emit) == Result::Sent);
        TEST(s.observe({1, 2, 3, 102}, wire(before), emit) == Result::Sent);
        TEST(sent.size() == 3 && sent[1] == wire(after) && sent[2] == wire(before));
    };
    send_now({3,0,{0,-66}}, {3,0,{0,-67}});
    send_now({3,0,{0,66}}, {3,0,{0,67}});
    send_now({3,0,{0,30}}, {3,0,{0,29}});
    send_now({3,0,{0,0,0,30}}, {3,0,{0,0,0,29}});
    TEST(!crossed({3,0,{11}}, {3,0,{12}}));
    TEST(!crossed({3,0,{0,0,12}}, {3,0,{0,0,13}}));
    TEST(!crossed({3,0,{0,-29}}, {3,0,{0,-30}}));
    for (int side : {-1, 1}) {
        send_now({3,0,{40*side,-47}}, {3,0,{40*side,-48}});
        send_now({3,0,{0,0,40*side,47}}, {3,0,{0,0,40*side,48}});
        send_now({3,0,{13*side}}, {3,0,{12*side}});
        send_now({3,0,{13*side}}, {3,0,{-13*side}});
        send_now({3,0,{69*side,50}}, {3,0,{70*side,50}});
        send_now({3,0,{20,69*side}}, {3,0,{20,70*side}});
        send_now({3,0,{0,0,69*side,20}}, {3,0,{0,0,70*side,20}});
    }
    // Enumerate all one-unit changes of either stick. Use the gameplay
    // callbacks to decide whether a deflection or shield shift qualifies.
    auto decisions = [](const Values& v) {
        crouch::Stick main{v.axes[0]/100.f, v.axes[1]/100.f};
        crouch::Stick c{v.axes[2]/100.f, v.axes[3]/100.f};
        crouch::DamageShift damage;
        damage.begin({});
        const bool displaced = damage.exit(main, c) != crouch::Stick{};
        shield::Reaction guard;
        guard.step({shield::Tick::Impact}, 0, true);
        const auto shift = guard.step({shield::Tick::Release, crouch::Stick{0,1}}, main.x, true).shift;
        return int(displaced) | (int(shift.x != 0) << 1) | (int(main.y <= -.6625f) << 2);
    };
    // An armed ledge can change its decision inside a single axis band.
    // Use the actual callback, with both facings and each stick in isolation.
    auto action = [](const Values& v, int facing, int base) {
        ledge::Input input{0, facing, false, false, false, false};
        auto& stick = base ? input.secondary : input.main;
        stick.x = v.axes[base] / 100.f;
        stick.y = v.axes[base+1] / 100.f;
        stick.angle = std::atan2(stick.y, std::abs(stick.x));
        ledge::Wait wait{10,true};
        const auto result = ledge::choose(wait,input);
        TEST(result.has_value());
        return result->action;
    };
    int changes = 0, ledge_changes = 0;
    for (int axis = 0; axis < 4; ++axis) {
        for (int other = -100; other <= 100; ++other) for (int x = -100; x < 100; ++x) {
            Values a{3};
            a.axes[axis] = x;
            a.axes[axis ^ 1] = other;
            Values b = a;
            ++b.axes[axis];
            for (int facing : {-1,1}) {
                if (action(a,facing,axis & 2) == action(b,facing,axis & 2)) continue;
                ++ledge_changes;
                TEST(crossed(a,b) && crossed(b,a));
                // Prime with the tilted endpoint when the other one
                // is neutral and would be correctly suppressed on entry.
                if (crossed(Values{3},a)) send_now(a,b);
                else send_now(b,a);
            }
            if (decisions(a) != decisions(b)) {
                ++changes;
                TEST(crossed(a,b) && crossed(b,a));
                send_now(a,b);
            }
        }
    }
    TEST(changes == 1601);
    TEST(ledge_changes > 0);
    std::printf("PASS %d ledge decision changes among 321600 adjacent pairs and facings\n", ledge_changes);
    // In-band one-unit drift still observes the normal analog throttle.
    Stream quiet;
    TEST(quiet.committed(1, 1, wire({3})));
    auto emit = [](int, const Bytes&) { return true; };
    TEST(quiet.observe({1,2,1,100}, wire({3,0,{70,50}}), emit) == Result::Sent);
    TEST(quiet.observe({1,2,2,101}, wire({3,0,{71,50}}), emit) == Result::Quiet);
    std::printf("PASS %d gameplay decision changes among 160800 adjacent axis pairs, both directions\n", changes);
}

// A late packet claiming the stick is still held cannot undo the release.
// A real commitment can, even when the predictive sample looked plausible.
static void jump_wire() {
    for (int axis : {1,3}) {
        Values v{3};
        v.axes[axis] = 30;
        const auto held = wire(v);
        v.axes[axis] = 29;
        const auto released = wire(v);
        Stream s;
        mu_net::InputTransport tx, rx;
        tx.reset(16683);
        rx.reset(16683);
        rx.set_accept_samples(true);
        using Packet = std::vector<uint8_t>;
        Packet commit, ack;
        std::vector<Packet> hints;
        auto send = [&](int n, const Bytes& pad) {
            tx.build_sample(n, pad.data(), hints.emplace_back());
            return !hints.back().empty();
        };
        auto deliver = [&](const Packet& p, uint64_t us) {
            TEST(rx.on_message(p.data(), p.size(), us, ack));
        };
        TEST(tx.commit(1, released.data()) && s.committed(1,1,released));
        tx.build_commit(1,commit);
        deliver(commit,10);
        TEST(s.observe({1,2,1,100},held,send) == Result::Sent);
        TEST(s.observe({1,2,2,101},released,send) == Result::Sent);
        TEST(hints.size() == 2);
        deliver(hints[1],110);
        deliver(hints[0],111);
        const auto* sample = rx.samples().best(2,1);
        TEST(sample && !std::memcmp(sample->pad,released.data(),size));
        TEST(rx.remote_latest() == 1 && rx.stats().samples_ignored == 1);
        TEST(tx.commit(2,held.data()) && s.committed(1,2,held));
        tx.build_commit(120,commit);
        deliver(commit,130);
        Bytes actual{};
        TEST(rx.remote_pad(2,actual.data()) && actual == held);
    }
}

int main() {
    stalled_reconnect();
    jump_wire();
    decision_edges();
    combat_edges();
    cardinal_revisions();
    dodge_revisions();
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
