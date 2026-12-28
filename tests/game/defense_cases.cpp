// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -ffp-contract=off -Iruntime/ppc tests/game/defense_cases.cpp
// Scripted guard and damage callbacks. No stage, health, tech or recovery model.
#include "../../game/runtime_adapter.h"
#include "../../host/driver_pad.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
unsigned cases, checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"case %u line %d: %s\n",cases,__LINE__,#x); std::exit(1); } } while(0)
bool close(float x, float y) { return std::abs(x-y) < .0001f; }

void exercise(int target, int side, int slope, int damage, float light,
              bool crouched, bool early_down, bool secondary) {
    ++cases;
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    for (auto& p : cfg.players) { p.flick = .7f; p.neutral = .2f; }
    RuntimeAdapter adapter;
    CHECK(adapter.start(mu_net::SessionDescriptor{},cfg));
    Controls stream;
    auto step = [&](int n, bool speculative) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        auto& p = pads.player[target];
        Events actors{};
        actors[0].present = actors[1].present = true;
        auto& e = actors[target];
        e.hitlag = n == 1 || n == 2 || n == 4 || n == 5;
        e.can_sdi = e.can_steer = true;
        const bool supported = slope != 2;
        const float nx = slope == 0 || !supported ? 0 : .6f*slope;
        const float ny = nx == 0 ? 1 : .8f;
        if (n == 1) e.guard = {shield::Tick::Impact,{},damage,light};
        if (n == 2 || n == 3) {
            e.guard.tick = n == 2 ? shield::Tick::Frozen : shield::Tick::Release;
            if (supported) e.guard.normal = crouch::Stick{nx,ny};
            if (!speculative) p.left_x = side;
        }
        if (n == 4) {
            e.damage = DamageTick::Impact;
            e.pre_hit = crouched ? crouch::Pose::SquatWait : crouch::Pose::Other;
            e.base_knockback = 120;
            e.damage_points = 9;
        }
        if (n == 5) e.damage = DamageTick::Frozen;
        if (n == 6 || n == 7) {
            e.damage = DamageTick::Release;
            e.velocity = {float(side*2),0};
            e.secondary_available = secondary;
        }
        if (!speculative && n >= 4) {
            if (early_down || n > 4) p.left_y = -1;
            p.right_x = -side; // Must be ignored without a mapped secondary stick.
        }
        host::pad_wire::Bytes packet;
        CHECK(host::pad_wire::pack(p,packet) && host::pad_wire::unpack(packet,p));
        Controls::Hitlag hitlag{};
        hitlag[target] = e.hitlag;
        stream.push(pads,hitlag);
        Effects out;
        CHECK(adapter.corrected(n,stream,actors,out));
        const auto& f = out[target];
        const auto& other = out[1-target];
        CHECK(!other.impact && !other.launch && !other.guard.stun && !other.guard.released);
        CHECK(!other.shift.x && !other.shift.y && !other.guard.shift.x && !other.guard.shift.y);
        CHECK(bool(f.guard.stun) == (n == 1));
        if (f.guard.stun) CHECK(close(*f.guard.stun,2 + damage*(1.425f-.975f*light)));
        CHECK(f.guard.released == (n == 3));
        const float shift = speculative || !supported ? 0 :
                            side * (n == 2 ? 3.96f : n == 3 ? 1.98f : 0.f);
        CHECK(close(f.guard.shift.x,ny*shift) && close(f.guard.shift.y,-nx*shift));
        CHECK(bool(f.impact) == (n == 4));
        if (f.impact) {
            CHECK(f.impact->knockback == (crouched ? 80 : 120));
            CHECK(f.impact->hitlag == (crouched ? 4 : 6));
        }
        CHECK(bool(f.launch) == (n == 6));
        if (f.launch) {
            // Full perpendicular input rotates by 18 degrees. The C-stick
            // affects displacement only, independently of launch steering.
            CHECK(close(f.launch->x, side*(speculative ? 2.f : 1.902113f)));
            CHECK(close(f.launch->y, speculative ? 0.f : -.618034f));
        }
        CHECK(f.shift.x == (!speculative && n == 6 && secondary ? -3*side : 0));
        const int down = n == 5 && !early_down ? -6 : n == 6 && !secondary ? -3 : 0;
        CHECK(f.shift.y == (speculative ? 0 : down));
        CHECK(f.contact.kind == DodgeLanding::None && !f.landing_lag && !f.press.buttons);
    };
    step(1,false);
    const auto checkpoint = stream;
    for (int n=2; n<=8; ++n) step(n,true);
    const auto stale = adapter.picture();
    stream = checkpoint;
    for (int n=2; n<=8; ++n) step(n,false);
    RuntimeAdapter::Tints tints;
    CHECK(adapter.frame() == 8 && !adapter.tints(stale,tints));
}
}

int main() {
    for (int slot : {0,1}) for (int side : {-1,1}) for (int slope : {-1,0,1,2})
    for (int damage : {2,10,20}) for (float light : {0.f,.5f,1.f})
    for (bool crouched : {false,true}) for (bool early_down : {false,true})
    for (bool secondary : {false,true})
        exercise(slot,side,slope,damage,light,crouched,early_down,secondary);
    std::printf("PASS %u scripted guard-to-damage corrections, %u checks\n",cases,checks);
}
