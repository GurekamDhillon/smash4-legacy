// SPDX-License-Identifier: GPL-3.0-or-later
// Integrated host callbacks only. No live match, physical inputs or collisions.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace gameplay;
using defense_input::GuardCheck;
using tech::Action;
using tech::Surface;
unsigned checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"defense line %d\n",__LINE__); std::exit(1); } } while(0)

void test(int i) {
    RuntimeAdapter a;
    MatchSetup cfg{};
    for (auto& slot : cfg.players) {
        slot.flick = .7f;
        slot.jump_buttons = os::PAD_X | os::PAD_Y;
    }
    cfg.rules.air_dodge_speed = 3.1f;
    cfg.rules.hitstun_per_knockback = .4f;
    mu_net::SessionDescriptor d{};
    CHECK(a.start(d,cfg));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& p = pads.player[i];
    Events events{};
    auto& e = events[i];
    e.present = events[1-i].present = true;
    auto& input = e.defense;
    Effects effects{};
    auto run = [&]() {
        CHECK(a.tick(a.frame(),pads,events,effects));
        CHECK(effects[1-i].defense == defense_input::Result{});
        return effects[i].defense;
    };
    auto sample = [&](uint32_t held) {
        input = {};
        input.pressure = 0;
        p.buttons = held;
        return run();
    };
    auto floor = [&](float x) {
        p.left_x = x;
        input.contact = tech::Contact{Surface::Floor};
        return run().contact;
    };

    e.facing = -1;
    sample(0);
    auto checkpoint = a.frame();
    for (int path : {0,1,2,0}) {
        if (a.frame() != checkpoint) CHECK(a.restore(checkpoint));
        sample(path == 1 ? 0 : os::PAD_L);
        for (int j=0; j<5; ++j) sample(path == 2 && j == 3 ? os::PAD_R : 0);
        CHECK(floor(-.2f) == tech::Decision{path ? Action::MissFloor : Action::RollForward,-1});
    }
    CHECK(floor(.2f) == tech::Decision{Action::RollBack,-1});
    CHECK(floor(0) == tech::Decision{Action::InPlace,-1});
    p.buttons = os::PAD_X;
    input.contact = tech::Contact{Surface::RightWallHug};
    CHECK(run().contact == tech::Decision{Action::WallJump,1});
    e.new_stock = true;
    p.buttons = 0;
    CHECK(run().contact == tech::Decision{Action::MissWall,-1});
    e.new_stock = false;
    sample(os::PAD_R);
    input.contact = tech::Contact{Surface::LeftWallHug};
    CHECK(run().contact == tech::Decision{Action::Wall,-1});
    sample(0);
    checkpoint = a.frame();
    // Rewind seven ticks. A late hard press must lose the entry and both
    // windows, even if replay is given identical continuation callbacks.
    for (bool late : {false,true,false}) {
        if (a.frame() != checkpoint) CHECK(a.restore(checkpoint));
        input = {};
        input.pressure = .25f;
        p.buttons = 0;
        run();
        if (late) run();
        else { input.pressure.reset(); run(); }
        input.pressure = 1.f;
        p.buttons = os::PAD_R;
        input.guard = GuardCheck::Convert;
        input.age = 1;
        auto r = run();
        CHECK(r.entered == !late && r.power.has_value() == !late);
        if (!late) CHECK(r.power == shield::PowerWindow{true,true});
        input.guard = GuardCheck::Continue;
        for (unsigned age : {1u,2u,3u,4u}) {
            input.age = age;
            r = run();
            CHECK(!r.entered && r.power.has_value() == !late);
            if (!late) CHECK(r.power == shield::PowerWindow{age < 2,age < 4});
        }
    }
    input.age = 0;
    CHECK(run().power == shield::PowerWindow{}); // expired, bogus age
    CHECK(a.restore(checkpoint+3)); // genuine rewind to immediately after entry
    input.age = 1;
    e.hitlag = true;
    CHECK(run().power == shield::PowerWindow{true,true});
    CHECK(run().power == shield::PowerWindow{true,true});
    e.hitlag = false;
    sample(0);
    input.pressure = 1;
    p.buttons = os::PAD_L;
    input.guard = GuardCheck::Raise;
    CHECK(run().entered);
    CHECK(!run().entered);
    auto reject = [&] {
        auto n = a.frame();
        CHECK(!a.tick(n,pads,events,effects) && a.frame() == n);
    };
    input.contact = tech::Contact{Surface::Floor};
    reject();
    input = {};
    input.contact = tech::Contact{Surface(99)};
    reject();
    input = {};
    input.pressure = std::numeric_limits<float>::quiet_NaN();
    reject();
    input = {};
    input.guard = GuardCheck::Raise;
    reject();
    input.pressure = 1;
    e.damage = DamageTick::Frozen;
    reject();
    e.damage = DamageTick::None;
    e.dodge = DodgeTick::Begin;
    reject();
    e.dodge = DodgeTick::None;
    e.platform_drop = platform::Window{platform::Action::Guard,0,true,true,false};
    reject();
    Controls pushed{};
    pushed.push(pads,{false,false});
    const auto previous = a.frame();
    CHECK(!a.corrected(int(previous-1),pushed,events,effects) && a.frame()==previous);
    CHECK(a.restore(previous-1));
    e.platform_drop.reset();
    e.new_stock = true;
    e.damage = DamageTick::Impact;
    e.resolved_knockback = 50;
    sample(0);
    CHECK(effects[i].hitstun_ticks == 20);
    e.new_stock = false;
    e.damage = DamageTick::None;
    e.resolved_knockback.reset();
    input.guard = GuardCheck::Raise;
    input.pressure = 1;
    p.buttons = os::PAD_R;
    CHECK(!run().entered && effects[i].hitstun_ticks == 19);
    input.guard = GuardCheck::None;
    CHECK(floor(0) == tech::Decision{Action::InPlace,-1} && !effects[i].hitstun_ticks);
    d.profile = Profile::Vanilla;
    CHECK(a.start(d));
    input = {};
    input.guard = GuardCheck::Raise;
    input.pressure = 1;
    CHECK(run() == defense_input::Result{});
    input.guard = GuardCheck::None;
    CHECK(!floor(1));
}
int main() {
    test(0);
    test(1);
    std::printf("PASS %u two-seat defense and correction checks, gameplay_accepted=0\n", checks);
}
