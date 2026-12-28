// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated decision tests. No collision detection or gameplay verification.
#include "../../game/tech_contact.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>

using namespace gameplay::tech;
namespace {
int checks = 0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr, "failure %d\n", __LINE__); std::exit(1); } } while (0)
constexpr Contact floor_hit{Surface::Floor};
void wait_ticks(Timers& t, int n) {
    for (int i = 0; i < n; ++i) t.advance(false,false);
}
void ground(int facing) {
    Timers t;
    auto act = [&](float x) { return decide(t,floor_hit,facing,x,0); };
    CHECK(act(0) == Decision{Action::MissFloor,facing});
    t.advance(true,false);
    CHECK(act(0) == Decision{Action::InPlace,facing});
    for (int dir : {-1,1}) {
        CHECK(act(dir*std::nextafter(.2f,0.f)).action == Action::InPlace);
        for (float x : {.2f,1.f})
            CHECK(act(dir*x) == Decision{dir == facing ? Action::RollForward : Action::RollBack,facing});
    }
    CHECK(decide(t,{Surface::Floor,true},facing,1,0).action == Action::MissFloor);
    wait_ticks(t,19);
    CHECK(act(0).action == Action::InPlace);
    t.advance(false,false);
    CHECK(act(1).action == Action::MissFloor);
    wait_ticks(t,19);
    CHECK(t.trigger == 39);
    t.advance(true,false);
    CHECK(t.interval == 39 && act(0).action == Action::MissFloor);
    wait_ticks(t,1);
    CHECK(t.interval == 39 && act(0).action == Action::MissFloor);
    wait_ticks(t,39);
    const auto checkpoint = t;
    t.advance(true,false);
    CHECK(t.interval == 40 && act(0).action == Action::InPlace);
    t.advance(true,false);
    CHECK(t.interval == 0 && act(1).action == Action::MissFloor);
    t = checkpoint;
    t.advance(true,false);
    CHECK(act(-1).action == (facing == 1 ? Action::RollBack : Action::RollForward));
    wait_ticks(t,1000);
    CHECK(t.trigger == 255 && t.jump == 255 && act(0).action == Action::MissFloor);
    t.advance(true,false);
    CHECK(t.interval == 255 && act(0).action == Action::InPlace);
}
void walls(Surface s, int facing, int result) {
    Timers t;
    auto act = [&](float y) { return decide(t,{s},facing,1,y); };
    CHECK(act(1) == Decision{Action::MissWall,facing});
    t.advance(false,true);
    wait_ticks(t,18);
    t.advance(true,false);
    CHECK(t.jump == 19 && act(-1) == Decision{Action::WallJump,result});
    t.advance(false,false);
    CHECK(t.jump == 20 && act(std::nextafter(.6625f,0.f)) == Decision{Action::Wall,result});
    CHECK(act(.6625f) == Decision{Action::WallJump,result});
    CHECK(decide(t,{s,true},facing,0,1).action == Action::MissWall);
    t.advance(true,true);
    CHECK(act(1).action == Action::MissWall);
    wait_ticks(t,40);
    t.advance(true,true);
    CHECK(act(0) == Decision{Action::WallJump,result});
    CHECK(decide(t,floor_hit,facing,0,1).action == Action::InPlace);
    wait_ticks(t,20);
    CHECK(act(1).action == Action::MissWall);
}
}

int main() {
    CHECK(!valid({Surface(99)}));
    CHECK(!valid({Surface(-1)}));
    Timers ports[2];
    ports[0].advance(true,false);
    CHECK(decide(ports[1],floor_hit,1,0,0).action == Action::MissFloor);
    CHECK(decide(ports[0],floor_hit,1,std::numeric_limits<float>::quiet_NaN(),0).action == Action::MissFloor);
    CHECK(decide(ports[0],floor_hit,0,0,0).action == Action::MissFloor);
    for (int facing : {-1,1}) {
        ground(facing);
        walls(Surface::RightWallHug,facing,1);
        walls(Surface::LeftWallHug,facing,-1);
        walls(Surface::BothWallHugs,facing,1);
    }
    std::printf("PASS %d synthetic tech decision checks, gameplay_accepted=0\n",checks);
}
