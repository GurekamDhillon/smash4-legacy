// SPDX-License-Identifier: GPL-3.0-or-later
// Real transport and prediction loop, synthetic combat events and driver clock.
#include "../../game/runtime_adapter.h"
#include "../../net/driver_peer.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using Bytes = host::pad_wire::Bytes;
using Packet = std::vector<uint8_t>;
constexpr int end_frame = 1 + s4net::horizon;
RuntimeAdapter corrected;
void check(bool ok, int line) {
    if (!ok) { std::fprintf(stderr, "defense rewind failed at line %d\n", line); std::exit(1); }
}
#define CHECK(expr) check((expr), __LINE__)
}

// The adapter owns the simulated fighter history. Nothing boots or renders here.
namespace driver {
uint64_t frame() { return corrected.frame(); }
void capture() {} // RuntimeAdapter::tick captures its own pre-step state.
bool restore(uint64_t n) { return corrected.restore(n); }
Step step(const Pads&) { return Step::Done; } // begin() advances the adapter
}

namespace {
Bytes stick(float x = 0, float y = 0, float secondary = 0, uint32_t buttons = 0) {
    os::Pad pad{os::PadKind::GameCube};
    pad.left_x = x;
    pad.left_y = y;
    pad.right_x = secondary;
    pad.buttons = buttons;
    Bytes b{};
    CHECK(host::pad_wire::pack(pad, b));
    return b;
}
Events hit(int n, int victim, bool crouching) {
    Events events{};
    events[0].present = events[1].present = true;
    auto& e = events[victim];
    e.hitlag = n < 4;
    if (n == 1) {
        e.damage = DamageTick::Impact;
        e.pre_hit = crouching ? crouch::Pose::SquatWait : crouch::Pose::Other;
        e.damage_points = 15;
        e.base_knockback = 120;
    } else if (n < 4) {
        e.damage = DamageTick::Frozen;
        e.can_sdi = true;
    } else if (n == 4) {
        e.damage = DamageTick::Release;
        e.velocity = {2,0};
        e.can_steer = e.secondary_available = true;
    }
    return events;
}
void trial(int victim, bool crouching, bool early) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    for (auto& p : cfg.players) p.flick = .7f;
    mu_net::SessionDescriptor desc;
    RuntimeAdapter linear;
    CHECK(linear.start(desc, cfg) && corrected.start(desc, cfg));
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(early);
    s4net::DriverPeer peer(1 - victim);
    std::array<Effects,end_frame + 1> expected{}, actual{};
    int published = 0;
    auto begin = [&](int n, const driver::Pads& pads) {
        CHECK(corrected.tick(n-1, pads, hit(n, victim, crouching), actual[n]));
    };
    auto confirm = [&](int n) {
        CHECK(++published == n);
        for (int i : {0, 1}) {
            const auto& a = actual[n][i];
            const auto& b = expected[n][i];
            CHECK(a.shift == b.shift && a.launch == b.launch);
            CHECK(bool(a.impact) == bool(b.impact));
            if (a.impact) {
                CHECK(a.impact->knockback == (crouching ? 80.f : 120.f));
                CHECK(a.impact->hitlag == (crouching ? 5.f : 8.f));
            }
        }
    };
    auto tick = [&] { CHECK(peer.tick(rx, begin, [](int){}, confirm)); };
    Packet reply;
    auto send = [&](const Packet& p) { CHECK(rx.on_message(p.data(), p.size(), 100, reply)); };
    auto sample = [&](int n, const Bytes& value) {
        Packet p;
        tx.build_sample(n, value.data(), p);
        return p;
    };
    for (int n = 1; n <= end_frame; ++n) {
        const auto remote = n == 2 ? stick(1) : n == 4 ? stick(0,1,-1) : stick();
        const auto own = stick();
        driver::Pads pads{};
        CHECK(host::pad_wire::unpack(own, pads.player[1 - victim]));
        CHECK(host::pad_wire::unpack(remote, pads.player[victim]));
        CHECK(linear.tick(n-1, pads, hit(n, victim, crouching), expected[n]));
        CHECK(rx.commit(n, own.data()) && tx.commit(n, remote.data()));
        if (n == 1) {
            Packet first;
            tx.build_commit(1, first);
            send(first);
        }
        if (n == 2) {
            auto press = sample(2, stick(1,0,0,os::PAD_A));
            auto revision = sample(2, stick(-1));
            send(revision);
            send(press); // older press arrives after the revised direction and release
            send(sample(3, stick()));
            send(sample(4, stick(0,-1,1)));
        }
        tick();
        CHECK(published == 1);
    }
    CHECK(expected[2][victim].shift.x > 0 && expected[4][victim].shift.x < 0);
    CHECK(expected[4][victim].launch && expected[4][victim].launch->y > 0);
    CHECK(actual[2][victim].shift.x <= 0 && actual[4][victim].launch);
    CHECK(early ? actual[4][victim].launch->y < 0 : actual[4][victim].launch->y == 0);
    CHECK(rx.stats().samples_received == (early ? 3u : 0u));
    Packet history;
    tx.build_commit(200, history);
    send(history);
    tick();
    CHECK(published == end_frame && peer.counts().rewinds == 1);
    CHECK(peer.counts().replayed == s4net::horizon && peer.counts().largest == s4net::horizon);
    send(history);
    tick();
    CHECK(published == end_frame && peer.counts().rewinds == 1);
}
enum class Route { Platform, Floor, Wall, Power };

// Without hints the peer repeats neutral and misses the action. With hints
// it speculates a phantom action which the authoritative history must undo.
void delayed(int slot, Route route, bool phantom) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    for (auto& p : cfg.players) {
        p.flick = .7f;
        p.jump_buttons = os::PAD_X;
    }
    RuntimeAdapter direct;
    CHECK(direct.start({},cfg) && corrected.start({},cfg));
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(phantom);
    s4net::DriverPeer peer(1-slot);
    std::array<Effects,end_frame+1> reference{}, speculative{};
    auto event = [&](int n, const driver::Pads& pads) {
        Events result{};
        result[0].present = result[1].present = true;
        auto& e = result[slot];
        const auto& remote = pads.player[slot];
        e.facing = slot ? -1 : 1;
        if (route == Route::Platform) {
            if (n >= 2 && n <= 4)
                e.platform_drop = platform::Window{platform::Action::Squat,0,true,false,n == 2};
        } else {
            auto& f = e.defense;
            f.pressure = remote.buttons & os::PAD_L ? 1.f : 0.f;
            if (route == Route::Power && n >= 2 && n <= 6) {
                f.guard = n == 2 ? defense_input::GuardCheck::Raise : defense_input::GuardCheck::Continue;
                f.age = unsigned(n-2);
            } else if (n == end_frame && route != Route::Power) {
                f.contact = tech::Contact{route == Route::Floor ? tech::Surface::Floor :
                                        slot ? tech::Surface::LeftWallHug : tech::Surface::RightWallHug};
            }
        }
        return result;
    };
    auto check_effect = [&](const Effects& row, int n, bool action) {
        const auto& effect = row[slot];
        const auto& other = row[1-slot];
        CHECK(!other.platform_pass && other.defense == defense_input::Result{});
        CHECK(bool(effect.platform_pass) == (action && route == Route::Platform && n == 4));
        if (effect.platform_pass)
            CHECK(effect.platform_pass->vertical == -.5f && effect.platform_pass->tilt_age == 0xfe);
        const auto& r = effect.defense;
        CHECK(bool(r.contact) == ((route == Route::Floor || route == Route::Wall) && n == end_frame));
        if (r.contact) {
            using A = tech::Action;
            const A expected = route == Route::Floor ? (action ? A::RollForward : A::MissFloor)
                                                      : (action ? A::WallJump : A::MissWall);
            CHECK(r.contact->action == expected && r.contact->facing == (slot ? -1 : 1));
        }
        CHECK(r.entered == (action && route == Route::Power && n == 2));
        CHECK(bool(r.power) == (action && route == Route::Power && n >= 2 && n <= 6));
        if (r.power) CHECK(r.power->reflect == (n < 4) && r.power->guard == (n < 6));
    };
    int published = 0;
    auto tick = [&] {
        CHECK(peer.tick(rx,[&](int n, const driver::Pads& pads) {
            return corrected.tick(n-1,pads,event(n,pads),speculative[n]);
        }, [](int){}, [&](int n) {
            CHECK(++published == n);
            check_effect(speculative[n],n,!phantom);
            CHECK(speculative[n][slot].defense == reference[n][slot].defense);
            CHECK(bool(speculative[n][slot].platform_pass) == bool(reference[n][slot].platform_pass));
        }));
    };
    Packet packet, reply;
    auto send = [&] { CHECK(!packet.empty() && rx.on_message(packet.data(),packet.size(),100,reply)); };
    for (int n=1; n<=end_frame; ++n) {
        Bytes command = stick();
        if (n == 2)
            command = route == Route::Platform ? stick(0,-1) :
                      stick(0,0,0,os::PAD_L | (route == Route::Wall ? os::PAD_X : 0u));
        if (route == Route::Floor && n == end_frame) command = stick(slot ? -1 : 1);
        const auto remote = phantom ? stick() : command;
        const auto own = stick();
        driver::Pads pads{};
        CHECK(host::pad_wire::unpack(own,pads.player[1-slot]) &&
              host::pad_wire::unpack(remote,pads.player[slot]));
        CHECK(direct.tick(n-1,pads,event(n,pads),reference[n]));
        check_effect(reference[n],n,!phantom);
        CHECK(rx.commit(n,own.data()) && tx.commit(n,remote.data()));
        if (n == 1) {
            tx.build_commit(1,packet);
            send();
        } else if (phantom && (n == 2 || n == 3 || n == end_frame)) {
            tx.build_sample(n,command.data(),packet);
            send();
        }
        tick();
        CHECK(published == 1);
        check_effect(speculative[n],n,phantom);
    }
    CHECK(!peer.counts().rewinds);
    tx.build_commit(200,packet);
    send();
    tick();
    CHECK(published == end_frame && peer.counts().rewinds == 1);
    CHECK(peer.counts().largest == s4net::horizon && peer.counts().replayed == s4net::horizon);
    send();
    tick();
    CHECK(published == end_frame && peer.counts().rewinds == 1);
}

}

int main() {
    for (int victim : {0,1}) for (bool crouching : {false,true}) for (bool early : {false,true})
        trial(victim, crouching, early);
    for (int slot : {0,1}) for (bool phantom : {false,true})
        for (auto route : {Route::Platform,Route::Floor,Route::Wall,Route::Power})
            delayed(slot,route,phantom);
    std::puts("PASS 16 depth-seven platform, floor tech, wall jump and power guard corrections, synthetic driver");
    std::puts("PASS eight synthetic defense corrections across seven frames, both ports, crouch and early input on/off");
}
