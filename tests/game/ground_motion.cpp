// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>

namespace {
using namespace gameplay;
using ground::Action;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failure at %d\n",__LINE__); std::exit(1); } } while (0)
unsigned checks, corrections;

void exercise(const Parameters& p, int port) {
    MatchSetup setup{};
    setup.rules.air_dodge_speed = 3.1f;
    for (auto& player : setup.players) player.flick = .7f;
    setup.players[port].stats = p;
    setup.players[port].jump_buttons = os::PAD_X;
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Legacy;
    RuntimeAdapter a;
    CHECK(a.start(d,setup));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& pad = pads.player[port];
    Events events{};
    auto& e = events[port];
    e.present = true;
    Effects effects{};
    auto tick = [&] {
        CHECK(a.tick(a.frame(),pads,events,effects));
        CHECK(!effects[1-port].ground_motion);
        return effects[port].ground_motion;
    };
    CHECK(!tick());
    const float max = p.walk_max_vel, friction = p.ground_friction;
    const float accel = p.walk_accel_mul + p.walk_accel_base;
    for (float sign : {-1.f,1.f}) {
        e.facing = int(sign);
        auto expect = [&](Action action, float speed, float stick, float traction,
                          float scale, float delta) {
            e.speed = sign * speed;
            pad.left_x = sign * stick;
            e.ground_motion = {action,traction,3.f,scale};
            auto motion = tick();
            CHECK(motion && motion->acceleration == sign * delta);
            if (action == Action::Walk)
                CHECK(motion->walk_x0 && *motion->walk_x0 == pad.left_x * max * scale * 1.3f);
            else CHECK(!motion->walk_x0);
            ++checks;
        };
        expect(Action::Wait,max,1,1,1,-friction);
        expect(Action::Wait,std::nextafter(max,10.f),1,1,1,-2*friction);
        expect(Action::Wait,friction/2,1,1,1,-friction/2);
        expect(Action::Wait,friction/2,1,.5f,1,-friction/4);
        expect(Action::Walk,max+1,0,1,1,-friction);
        expect(Action::Walk,0,1,1,1,accel);
        expect(Action::Walk,-max,1,1,1,accel);
        expect(Action::Walk,max/2,1,1,1,accel/4);
        expect(Action::Walk,0,1,.5f,.5f,accel/4);
        expect(Action::Walk,max,1,1,1,0);
        expect(Action::Walk,max+.01f,1,1,1,max-(max+.01f));
        expect(Action::Walk,max+1,1,2,1,-friction);
        expect(Action::Walk,4,1,.5f,1,-.5f);
        expect(Action::Walk,0,1,0,1,0);
    }

    // Skip interrupted physics, but retain the live input edge history.
    e.hitlag = true; CHECK(!tick()); e.hitlag = false;
    e.damage = DamageTick::Impact; CHECK(!tick()); e.damage = DamageTick::None;
    e.dash.conflicting_action = true; CHECK(!tick()); e.dash.conflicting_action = false;
    e.can_jump = true; pad.buttons = os::PAD_X; CHECK(!tick());
    e.can_jump = false; pad.buttons = 0;
    e.speed = 0;
    e.ground_motion = {Action::Walk,1,3,1};
    const int first = int(a.frame()) + 1;
    auto predicted = tick();
    CHECK(predicted && predicted->acceleration == accel);
    auto old = a.picture();
    Controls pushed{};
    pad.left_x = -1;
    pushed.push(pads,{});
    e.ground_motion->traction = std::numeric_limits<float>::quiet_NaN();
    CHECK(!a.corrected(first,pushed,events,effects) && a.picture().id == old.id);
    e.ground_motion = {Action::Walk,.5f,3,1};
    e.fall = {0,0,false};
    CHECK(!a.corrected(first,pushed,events,effects) && a.picture().id == old.id);
    e.fall.reset();
    e.speed = -max/2;
    CHECK(a.corrected(first,pushed,events,effects) && a.picture().id != old.id);
    CHECK(effects[port].ground_motion && effects[port].ground_motion->acceleration == -accel/8);
    ++corrections;
    d.profile = Profile::Vanilla;
    CHECK(a.start(d) && !tick());
}
}

int main(int argc, char** argv) {
    CHECK(argc == 1 || argc == 2);
    if (argc == 2) {
        std::ifstream input(argv[1]);
        Table table;
        CHECK(table.load(input));
        for (const auto& f : table.fighters)
            for (int port : {0,1}) exercise(f.stats,port);
    } else {
        Parameters p{};
        p.walk_max_vel = 1;
        p.walk_accel_mul = .125f;
        p.walk_accel_base = .0625f;
        p.ground_friction = .0625f;
        for (int port : {0,1}) exercise(p,port);
    }
    std::printf("PASS %u ground motion checks, %u corrections, gameplay_accepted=0\n",checks,corrections);
}
