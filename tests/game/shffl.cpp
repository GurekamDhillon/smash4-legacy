// SPDX-License-Identifier: GPL-3.0-or-later
// SHFFL at the corrected host callback boundary. The fighter supplies squat
// frames, aerial eligibility, tilt age, fast-fall state and lagged contact.
// These synthetic callbacks make no claim about a move's actual frame data.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
using namespace gameplay;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
unsigned traces;

void exercise(const Parameters& p, int port, bool manual) {
    MatchSetup setup{};
    setup.rules.air_dodge_speed = 3.1f;
    for (auto& player : setup.players) {
        player.flick = .7f;
        player.jump_buttons = os::PAD_X;
        player.stats = p;
    }
    mu_net::SessionDescriptor session{};
    session.profile = Profile::Legacy;
    session.manual_l_cancel = manual ? uint8_t(1u << port) : 0;
    RuntimeAdapter host;
    CHECK(host.start(session,setup));
    Controls controls{};
    controls.l_cancel[port].configure(manual);
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& pad = pads.player[port];
    Events actors{};
    for (auto& actor : actors) actor.present = true;
    auto& e = actors[port];
    int wire = 0;
    auto step = [&] {
        controls.push(pads);
        Effects fx{};
        CHECK(host.corrected(++wire,controls,actors,fx));
        CHECK(host.frame() == uint64_t(wire));
        const auto& idle = fx[1-port];
        CHECK(!idle.takeoff && !idle.press.buttons && !idle.fall && !idle.landing_lag && !idle.flash.amount);
        return fx[port];
    };

    CHECK(p.jump_startup_time > 1 && p.jump_startup_time < 10000);
    const int last = int(p.jump_startup_time);
    float vy = 0;
    for (int i=0; i<=last; ++i) {
        e.squat = {FighterEvents::JumpSource::Buttons,float(i),false};
        pad.buttons = i == 0 ? uint32_t(os::PAD_X) : 0u;
        const auto fx = step();
        if (i < last) { CHECK(!fx.takeoff); continue; }
        CHECK(fx.takeoff && fx.takeoff->short_hop);
        vy = fx.takeoff->velocity.vy;
        CHECK(vy == p.hop_v_initial_velocity && vy > 0);
    }
    e.squat.reset();
    // Inject an eligible neutral A edge. Continued eligibility while held
    // must not repeat it. Down during ascent cannot start a fast fall.
    e.eligible_press = os::PAD_A;
    pad.buttons = os::PAD_A;
    bool aerial = false;
    int airborne = 0;
    while (vy >= 0) {
        pad.left_y = airborne++ == 1 ? -1.f : 0.f;
        e.fall = {vy,0,false};
        const auto fx = step();
        CHECK(fx.press.buttons == (aerial ? 0u : uint32_t(os::PAD_A)));
        aerial |= fx.press.buttons == os::PAD_A;
        CHECK(fx.fall && !fx.fall->entered && !fx.landing_lag);
        CHECK(fx.fall->vertical == std::max(vy-p.gravity,-p.terminal_velocity));
        CHECK(fx.fall->vertical < vy);
        vy = fx.fall->vertical;
    }
    CHECK(aerial);
    e.eligible_press = 0;
    const int start = wire;
    const auto saved = controls;
    // Restore both the host input history and fighter-owned vertical state.
    // Each pass replaces the previous prediction at exactly the same ticks.
    auto descend = [&](float y, uint8_t age, bool fast, bool shoulder) {
        wire = start;
        controls = saved;
        pad.buttons = 0;
        pad.left_y = y;
        e.fall = {vy,age,false};
        const auto first = step();
        CHECK(first.fall && first.fall->entered == fast && !first.landing_lag);
        CHECK(first.fall->vertical == (fast ? -p.fast_fall_velocity : std::max(vy-p.gravity,-p.terminal_velocity)));
        pad.left_y = 0;
        pad.buttons = shoulder ? uint32_t(os::PAD_L) : 0u;
        e.fall = {first.fall->vertical,0,first.fall->entered};
        const auto next = step();
        CHECK(next.fall && !next.fall->entered && !next.landing_lag);
        CHECK(next.fall->vertical == (fast ? -p.fast_fall_velocity :
                                      std::max(first.fall->vertical-p.gravity,-p.terminal_velocity)));
        pad.buttons = 0;
        e.fall->vertical = next.fall->vertical;
        e.landing = Aerial::Neutral;
        const auto land = step();
        const float half = std::max(1.f,std::trunc(p.landingairn_lag*.5f));
        CHECK(!land.fall && land.landing_lag == (manual && !shoulder ? p.landingairn_lag : half));
        if (manual) CHECK(land.flash.amount > 0 && (shoulder ? land.flash.g == 1 : land.flash.r == 1));
        else CHECK(!land.flash.amount);
        e.fall.reset();
        e.landing.reset();
        CHECK(!step().landing_lag);
    };
    descend(std::nextafter(-.6625f,0.f),0,false,false);
    descend(-.6625f,4,false,false);
    descend(-.6625f,3,true,manual);
    // Retract the edge and restore it again. No success, tint or fall latch
    // from the discarded future may survive into the replacement branch.
    descend(0,0,false,false);
    descend(-.6625f,3,true,manual);
    ++traces;
}
}

int main(int argc, char** argv) {
    CHECK(argc == 1 || argc == 2);
    auto run = [](const Parameters& p) {
        for (int port : {0,1}) for (bool manual : {false,true}) exercise(p,port,manual);
    };
    if (argc == 2) {
        Table table{};
        std::ifstream file(argv[1]);
        CHECK(table.load(file));
        for (const auto& fighter : table.fighters) run(fighter.stats);
    } else {
        // Same synthetic values as the focused jump, fall and landing tests.
        Parameters p{};
        p.jump_startup_time = 4;
        p.jump_h_max_velocity = p.jump_h_initial_velocity = 1;
        p.jump_v_initial_velocity = 3;
        p.hop_v_initial_velocity = 1.5f;
        p.gravity = .125f;
        p.terminal_velocity = 2;
        p.fast_fall_velocity = 3;
        p.landingairn_lag = 19;
        run(p);
    }
    std::printf("PASS %u SHFFL host traces, aerial/contact injected, gameplay_accepted=0\n",traces);
}
