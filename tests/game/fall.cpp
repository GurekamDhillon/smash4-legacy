// SPDX-License-Identifier: GPL-3.0-or-later
// Plain airborne physics only. No title, animation or collision solver.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>

using namespace gameplay;
namespace {
#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr,"failed at %d\n",__LINE__); std::exit(1); } } while (0)
unsigned ticks, corrections;

void exercise(const Parameters& stats, int port) {
    MatchSetup setup{};
    setup.rules.air_dodge_speed = 3.1f;
    setup.rules.air_dodge_decay = .9f;
    for (auto& p : setup.players) p.flick = .7f;
    setup.players[port].stats = stats;
    mu_net::SessionDescriptor session{};
    session.profile = Profile::Legacy;
    RuntimeAdapter adapter;
    REQUIRE(adapter.start(session,setup));
    Events events{};
    auto& e = events[port];
    e.present = true;
    Effects fx{};
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& pad = pads.player[port];
    auto tick = [&] {
        REQUIRE(adapter.tick(adapter.frame(),pads,events,fx));
        REQUIRE(!fx[1-port].fall);
        ++ticks;
    };
    for (float start : {stats.jump_v_initial_velocity,stats.hop_v_initial_velocity}) {
        float vy = start;
        for (int i = 0; i < 160; ++i) {
            e.fall = {vy,255,false};
            tick();
            vy -= stats.gravity;
            if (vy < -stats.terminal_velocity) vy = -stats.terminal_velocity;
            REQUIRE(fx[port].fall && !fx[port].fall->entered && fx[port].fall->vertical == vy);
        }
        REQUIRE(vy == -stats.terminal_velocity);
    }
    // The input is checked before the apex turns into downward velocity.
    for (float stick : {-.66f,-.6625f,-.67f,-1.f}) {
        pad.left_y = stick;
        for (uint8_t age : {0,3,4,254}) {
            e.fall = {0,age,false};
            tick();
            REQUIRE(fx[port].fall && !fx[port].fall->entered && fx[port].fall->vertical == -stats.gravity);
            e.fall = {-stats.gravity,age,false};
            tick();
            const bool enter = stick != -.66f && (age == 0 || age == 3);
            REQUIRE(fx[port].fall && fx[port].fall->entered == enter);
            if (enter) REQUIRE(fx[port].fall->vertical == -stats.fast_fall_velocity);
        }
    }
    pad.left_y = 0;
    e.fall = {-stats.gravity,254,true};
    tick();
    REQUIRE(fx[port].fall && !fx[port].fall->entered && fx[port].fall->vertical == -stats.fast_fall_velocity);
    e.hitlag = true;
    tick();
    REQUIRE(!fx[port].fall);
    e.hitlag = false;
    e.landing = Aerial::Neutral;
    tick();
    REQUIRE(!fx[port].fall && fx[port].landing_lag);
    e.landing.reset();
    const int at = int(adapter.frame());
    e.fall = {-stats.gravity,0,false};
    for (int n=0; n<7; ++n) tick();
    Controls pushed{};
    pad.left_y = -1;
    pushed.buttons[port].push(pad);
    e.fall->vertical = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(!adapter.corrected(at+1,pushed,events,fx) && adapter.frame() == uint64_t(at+7));
    for (int n=0; n<7; ++n) {
        e.fall = {n ? -stats.fast_fall_velocity : -stats.gravity,uint8_t(n),n != 0};
        pad.left_y = n ? 0.f : -1.f;
        pushed.buttons[port].push(pad);
        REQUIRE(adapter.corrected(at+1+n,pushed,events,fx));
        REQUIRE(fx[port].fall && fx[port].fall->entered == (n == 0));
        REQUIRE(fx[port].fall->vertical == -stats.fast_fall_velocity);
        ++corrections;
    }
    // Replay the same seven ticks with a different tap and contact time.
    // The fighter supplies incoming velocity, including its sign at the apex.
    // Ordinary ground contact has no aerial landing-lag event.
    for (bool late_tap : {true,false,true}) {
        Controls replay{};
        float incoming = late_tap ? -stats.gravity : stats.gravity;
        for (int n=0; n<7; ++n) {
            const bool grounded = late_tap && n >= 5;
            pad.left_y = n ? 0.f : -1.f;
            replay.buttons[port].push(pad);
            e.fall.reset();
            if (!grounded) e.fall = {incoming,uint8_t(n),late_tap && n!=0};
            REQUIRE(adapter.corrected(at+1+n,replay,events,fx));
            REQUIRE(!fx[1-port].fall && !fx[port].landing_lag);
            REQUIRE(fx[port].fall.has_value() == !grounded);
            if (!grounded) {
                REQUIRE(fx[port].fall->entered == (late_tap && !n));
                incoming = late_tap ? -stats.fast_fall_velocity :
                    std::max(incoming - stats.gravity, -stats.terminal_velocity);
                REQUIRE(fx[port].fall->vertical == incoming);
            }
            ++corrections;
        }
    }
    e.fall = {-stats.gravity,0,false};
    session.profile = Profile::Vanilla;
    REQUIRE(adapter.start(session,setup));
    tick();
    REQUIRE(!fx[port].fall);
}
} // namespace

int main(int argc, char** argv) {
    REQUIRE(argc == 1 || argc == 2);
    if (argc == 2) {
        std::ifstream file(argv[1]);
        Table table{};
        REQUIRE(table.load(file));
        for (const auto& f : table.fighters)
            for (int port : {0,1}) exercise(f.stats,port);
    } else {
        Parameters p{};
        p.gravity = .125f;
        p.terminal_velocity = 2;
        p.fast_fall_velocity = 3;
        p.jump_v_initial_velocity = 4;
        p.hop_v_initial_velocity = 1.5f;
        p.landingairn_lag = 19;
        for (int port : {0,1}) exercise(p,port);
    }
    std::printf("PASS fall: %u ordinary adapter ticks, %u corrected ticks, gameplay_accepted=0\n",ticks,corrections);
}
