// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/ledge.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using namespace gameplay::ledge;
int checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr,"failure %d\n",__LINE__); std::exit(1); } } while(0)

void occupancy(int side) {
    Contact free{};
    (side == 1 ? free.left : free.right).reachable = true;
    Contact occupied = free;
    include_other(occupied,{true,side,true,true});
    CHECK(!catch_facing(occupied,{},0));
    include_other(free,{false,side,true,true});
    include_other(free,{true,side,false,false});
    include_other(free,{true,-side,true,true});
    CHECK(catch_facing(free,{},0)==side);
    CHECK(!catch_facing(free,{},-.66f));
    CHECK(catch_facing(free,{},std::nextafter(-.66f,0.f))==side);
    Cooldown owner;
    owner.release();
    for (int i=0; i<30; ++i) {
        CHECK(!catch_facing(free,owner,0));
        CHECK(catch_facing(free,{},0)==side);
        owner.advance();
    }
    CHECK(catch_facing(free,owner,0)==side);
    owner.advance();
    CHECK(!owner.remaining);
    free.sandbag = true;
    CHECK(!catch_facing(free,{},0));
    free.sandbag = false;
    free.stamina_dead = true;
    CHECK(!catch_facing(free,{},0));
}

void options(int facing, float percent, Variant variant, unsigned duration) {
    Input neutral{percent,facing,false,false,false,true};
    auto w = enter(percent);
    CHECK(w.remaining == duration && !w.armed);
    auto i = neutral;
    i.main.x = -.25f*facing;
    CHECK(choose(w,i) == Choice{Action::Wait} && !w.armed);
    i.main.x = std::nextafter(.25f,0.f);
    CHECK(choose(w,i) == Choice{Action::Wait} && w.armed);
    const auto checkpoint = w;
    auto test = [&](Input v, Choice expected) {
        auto copy = checkpoint;
        CHECK(choose(copy,v)==expected);
    };
    i.main.x = .25f*facing;
    test(i,{Action::Climb,variant});
    i.main.angle = -.87266463f;
    i.main.y = -.2979384f;
    test(i,{Action::Drop});
    i.main.angle = std::nextafter(i.main.angle,0.f);
    test(i,{Action::Climb,variant});
    i.main.x *= -1;
    i.main.y *= -1;
    i.main.angle = .87266463f;
    test(i,{Action::Drop});
    i.main.angle = std::nextafter(i.main.angle,1.f);
    test(i,{Action::Climb,variant});
    i = neutral;
    i.secondary.x = -.25f*facing;
    test(i,{Action::Drop});
    i.main.x = .25f*facing;
    test(i,{Action::Climb,variant});
    i.main = {};
    i.secondary.x = .25f*facing;
    test(i,{Action::Wait});
    i.secondary.x = .8f*facing;
    i.jump_requested = true;
    test(i,{Action::Roll,variant});
    i.allow_c_roll = false;
    test(i,{Action::Jump,variant});
    i.allow_c_roll = true;
    i.previous_x = i.secondary.x;
    test(i,{Action::Jump,variant});
    i.secondary.y = .6625f;
    test(i,{Action::Attack,variant});
    i.previous_y = i.secondary.y;
    test(i,{Action::Jump,variant});
    i.guard_pressed = true;
    test(i,{Action::Roll,variant});
    i.attack_pressed = true;
    test(i,{Action::Attack,variant});
    i.facing = 0;
    CHECK(!choose(w,i) && w.remaining==duration);
    i = neutral;
    i.main.x = std::numeric_limits<float>::quiet_NaN();
    CHECK(!choose(w,i));
    w = checkpoint;
    for (unsigned n=1; n<duration; ++n) w.animate();
    CHECK(choose(w,neutral)==Choice{Action::Wait});
    w.animate();
    CHECK(choose(w,neutral)==Choice{Action::Timeout});
    i = neutral;
    i.jump_requested = true;
    CHECK(choose(w,i)==Choice{Action::Jump,variant});
    w.animate();
    CHECK(!w.remaining);
}
int main() {
    CHECK(!catch_facing({}, {},0));
    Contact both{{true,false},{true,false}};
    CHECK(catch_facing(both,{},0)==1);
    include_other(both,{true,-1,false,true});
    CHECK(!catch_facing(both,{},0));
    CHECK(protect(0)==30 && protect(29)==30 && protect(50)==50);
    CHECK(Choice{Action::Drop}.releases_with_cooldown());
    CHECK(Choice{Action::Timeout}.releases_with_cooldown());
    CHECK(!Choice{Action::Roll}.releases_with_cooldown());
    for (int side : {1,-1}) {
        occupancy(side);
        options(side,std::nextafter(100.f,0.f),Variant::Quick,640);
        options(side,100,Variant::Slow,480);
    }
    std::printf("PASS %d synthetic ledge decision checks, gameplay_accepted=0\n",checks);
}
