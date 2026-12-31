// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic action decisions. Fighter-specific and unconfirmed paths stay external.
#include "../../game/runtime_adapter.h"
#include "../../host/fighter_landing.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace gameplay;
using Source = FighterEvents::JumpSource;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failure at %d\n",__LINE__); std::exit(1); } } while (0)

void exercise(int port, Source source) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.1f;
    for (auto& slot : cfg.players) slot.flick = .7f;
    auto& player = cfg.players[port];
    player.jump_buttons = os::PAD_X;
    auto& stats = player.stats;
    stats.max_jumps = 2;
    stats.air_jump_h_multiplier = 1.5f;
    stats.air_jump_v_multiplier = .75f;
    stats.jump_v_initial_velocity = 4;
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Legacy;
    RuntimeAdapter adapter;
    CHECK(adapter.start(d,cfg));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& p = pads.player[port];
    p.left_x = -.5f;
    Events events{};
    auto& e = events[port];
    e.present = true;
    e.speed = 30;
    e.facing = -1;
    Effects fx{};
    auto step = [&]() {
        CHECK(adapter.tick(adapter.frame(),pads,events,fx));
        CHECK(!fx[1-port].air_jump);
        return fx[port].air_jump;
    };
    p.buttons = os::PAD_X;
    CHECK(!step()); // Gesture alone never creates an action.
    p.buttons = 0;
    e.basic_air_jump = {1,source};
    e.hitlag = true;
    CHECK(!step());
    e.hitlag = false;
    e.dash.conflicting_action = true;
    CHECK(!step());
    e.dash.conflicting_action = false;
    if (source == Source::Buttons) p.buttons = os::PAD_X;
    else p.left_y = 1;
    const auto start = adapter.frame();
    auto request = [&](float x, float vx) {
        p.left_x = x;
        e.basic_air_jump->used = 1;
        const auto jump = step();
        CHECK(jump && jump->velocity.vx == vx && jump->velocity.vy == 3 && jump->used == 2);
        e.basic_air_jump->used = jump->used;
        CHECK(!step()); // Resolver supplied the updated count.
    };
    request(-.5f,-.75f);
    CHECK(adapter.restore(start));
    request(1,1.5f);
    CHECK(adapter.restore(start));
    request(0,0);
    auto reject = [&] {
        auto n = adapter.frame();
        CHECK(!adapter.tick(n,pads,events,fx) && adapter.frame() == n && !fx[port].air_jump);
    };
    for (unsigned used : {0u,3u}) {
        e.basic_air_jump->used = used;
        reject();
    }
    e.basic_air_jump = {1,Source::CStick};
    reject();
    e.basic_air_jump = {1,source};
    e.dash.grounded = true;
    reject();
    e.dash.grounded = false;
    e.fall = {-1,1,false};
    reject();
    e.fall.reset();
    stats.max_jumps = 6;
    CHECK(adapter.start(d,cfg));
    reject();
    stats.max_jumps = 2;
    stats.air_jump_h_multiplier = std::numeric_limits<float>::quiet_NaN();
    CHECK(adapter.start(d,cfg));
    reject();
    stats.air_jump_h_multiplier = 1.5f;
    d.profile = Profile::Vanilla;
    CHECK(adapter.start(d,cfg) && !step());
}

// An airborne request was sampled before the status write. Replaying
// the same tick with confirmed ground contact must retire that request.
void contact(int port, bool launch) {
    MatchSetup cfg{};
    cfg.rules = {.03f,.4f,.051f,60,3,.9f,10};
    for (auto& player : cfg.players) player.flick = .7f;
    auto& stats = cfg.players[port].stats;
    stats.max_jumps = 2;
    stats.jump_v_initial_velocity = 4;
    stats.air_jump_v_multiplier = .75f;
    stats.landingairn_lag = 18;
    RuntimeAdapter adapter;
    CHECK(adapter.start({},cfg));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events ev{};
    Effects fx{};
    auto& e = ev[port];
    e.present = true;
    if (launch) e.damage = DamageTick::Impact;
    CHECK(adapter.tick(0,pads,ev,fx));
    if (launch) {
        e.damage = DamageTick::Release;
        e.velocity = {3,0};
        e.air_release = {100,AirLaunch::Axis::Right};
    }
    CHECK(adapter.tick(1,pads,ev,fx) && bool(fx[port].launch)==launch);
    const host::FighterKey key{{unsigned(port),11},0};
    for (unsigned to : {0xeu,0x16u,0x18u,0xeu}) {
        host::FighterCallback cb{key,{}};
        cb.event.present = true;
        if (launch) cb.event.continue_launch = true;
        else cb.event.basic_air_jump = {1,Source::MainStick};
        const bool grounded = to!=0xe;
        const host::AerialDecision decision{key,3,
            {AirRoute::Common,0x34,to,0x68,0x6d,grounded,to==0x18}};
        const host::AerialCommit write{key,3,0x34,to,to,to,to};
        auto stale = write;
        ++stale.owner.handle;
        CHECK(!bind_aerial_entry(cb,3,decision,stale));
        CHECK(bool(cb.event.basic_air_jump)==!launch && cb.event.continue_launch==launch);
        CHECK(bind_aerial_entry(cb,3,decision,write));
        e = cb.event;
        Controls replay{};
        replay.push(pads);
        CHECK(adapter.corrected(3,replay,ev,fx));
        CHECK(bool(fx[port].air_jump)==(!grounded && !launch));
        CHECK(bool(fx[port].decayed_launch)==(!grounded && launch));
        CHECK(bool(fx[port].landing_lag)==(to==0x18));
    }
}

int main() {
    for (int port : {0,1}) for (bool launch : {false,true}) contact(port,launch);
    for (int port : {0,1})
        for (auto source : {Source::Buttons,Source::MainStick}) exercise(port,source);
    std::puts("PASS ordinary aerial impulses, exhaustion and rewind on both ports, gameplay_accepted=0");
}
