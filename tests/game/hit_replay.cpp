// SPDX-License-Identifier: GPL-3.0-or-later
// The attack resolver here is scripted. The modifier, reaction, hitstun and
// cardinal launch path under test are the actual host simulation.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace gameplay;
using attack::Modifier;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failure at %d\n",__LINE__); std::exit(1); } } while (0)
void run(int target, bool stock, bool repeated, bool boost) {
    RuntimeAdapter sim;
    MatchSetup setup{};
    setup.rules = {.03f,.4f,.051f,60,3,.9f,10};
    for (auto& p : setup.players) p.flick = .7f;
    mu_net::SessionDescriptor profile{};
    profile.profile = stock ? Profile::Vanilla : Profile::Legacy;
    CHECK(!sim.hit_modifier(Modifier::FreshBonus,12,15));
    CHECK(sim.start(profile,setup));
    CHECK(sim.hit_modifier(Modifier::Unresolved,12,15).has_value() == stock);
    if (!stock) {
        CHECK(!sim.hit_modifier(Modifier::GlobalRage,12,std::numeric_limits<float>::infinity()));
        CHECK(!sim.hit_modifier(Modifier::FreshBonus,std::numeric_limits<float>::quiet_NaN(),15));
    }
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Effects fx{};
    const auto& f = fx[target];
    auto tick = [&](FighterEvents e) {
        Events ev{};
        e.present = true;
        ev[target] = e;
        CHECK(sim.tick(sim.frame(),pads,ev,fx));
        CHECK(!fx[1-target].impact && !fx[1-target].launch && !fx[1-target].decayed_launch);
    };
    tick({});
    // Force a correction across all seven ticks. Only global rage changes.
    for (bool high : {false,true,false}) {
        if (sim.frame() > 1) CHECK(sim.restore(1));
        auto apply = [&](Modifier m, float before, float after) {
            auto v = sim.hit_modifier(m,before,after);
            CHECK(v);
            return *v;
        };
        const auto type = repeated ? Modifier::Staling : Modifier::FreshBonus;
        const float damage = apply(type,12,repeated ? 9 : 15);
        // Arbitrary fixture values, not a reconstruction of the game's curve.
        const float base = 4*damage;
        const float queued = apply(type,base,repeated ? base-4 : base+3);
        const float scaled = apply(Modifier::FighterSpecific,queued,boost ? queued+6 : queued);
        const float kb = apply(Modifier::GlobalRage,scaled,high ? scaled+12 : scaled);
        const float want = (repeated ? 32 : stock ? 63 : 48) + (boost ? 6 : 0) + (stock && high ? 12 : 0);
        CHECK(damage == (repeated ? 9 : stock ? 15 : 12));
        CHECK(kb == want);
        FighterEvents hit{};
        hit.damage = DamageTick::Impact;
        hit.base_knockback = kb;
        hit.damage_points = int(damage);
        hit.resolved_knockback = kb;
        tick(hit);
        if (stock) CHECK(!f.impact && !f.hitstun_ticks);
        else {
            CHECK(f.impact && f.impact->knockback == want);
            CHECK(f.impact->hitlag == (repeated ? 6 : 7));
            CHECK(f.hitstun_ticks == int(want*.4f));
        }
        FighterEvents release{};
        release.damage = DamageTick::Release;
        release.air_release = FighterEvents::AirRelease{kb, AirLaunch::Axis::Right};
        release.velocity = {kb*.03f,0};
        tick(release);
        if (stock) CHECK(!f.launch);
        else CHECK(f.launch && f.launch->x == want*.03f && !f.launch->y);
        float speed = want*.03f;
        for (int i=0; i<5; ++i) {
            FighterEvents airborne{};
            airborne.continue_launch = true;
            airborne.hitlag = i == 2;
            tick(airborne);
            if (!airborne.hitlag) speed -= .051f;
            if (stock) CHECK(!f.decayed_launch);
            else CHECK(f.decayed_launch && f.decayed_launch->x == speed && !f.decayed_launch->y);
        }
        CHECK(sim.frame() == 8);
    }
}
}
int main() {
    for (int slot : {0,1}) for (bool stock : {false,true})
        for (bool repeat : {false,true}) for (bool boost : {false,true})
            run(slot,stock,repeat,boost);
    std::puts("PASS 48 synthetic hit chains, both seats and profiles, 32 seven-tick restores");
}
