// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary hitstun at the host boundary. All events are scripted.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace gameplay;
static unsigned checks;
#define REQUIRE(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

static void trial(int port, float kb, int duration, unsigned action, int attempt, bool vanilla) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    cfg.rules.hitstun_per_knockback = .4f;
    for (auto& p : cfg.players) { p.flick = .7f; p.neutral = .2f; }
    mu_net::SessionDescriptor d{};
    if (vanilla) d.profile = Profile::Vanilla;
    RuntimeAdapter adapter;
    REQUIRE(adapter.start(d,cfg));
    Effects fx{};
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto sample = [&](FighterEvents e, int remaining) {
        Events ev{};
        e.present = true;
        ev[port] = e;
        REQUIRE(adapter.tick(adapter.frame(),pads,ev,fx));
        REQUIRE(fx[port].hitstun_ticks == (vanilla ? 0 : remaining));
        REQUIRE(fx[1-port].hitstun_ticks == 0);
    };
    FighterEvents impact{};
    impact.damage = DamageTick::Impact;
    impact.base_knockback = 180; // Deliberately distinct from the supplied final value.
    impact.pre_hit = crouch::Pose::Squat;
    impact.resolved_knockback = kb;
    sample(impact,duration);
    for (int pass = 0; pass < 3; ++pass) {
        if (pass) REQUIRE(adapter.restore(1));
        pads.player[port].buttons = 0;
        FighterEvents e{};
        e.damage = DamageTick::Frozen;
        sample(e,duration);
        e.damage = DamageTick::Release;
        sample(e,duration);
        e = {};
        e.hitlag = true;
        sample(e,duration);
        for (int i=1; i<=4; ++i) {
            e = {};
            e.new_stock = pass == 1 && i == 1;
            e.eligible_press = action;
            if (action == os::PAD_L && i == attempt) {
                e.dodge = DodgeTick::Begin;
                e.origin = DodgeOrigin::Airborne;
                e.can_dodge = true;
            }
            pads.player[port].buttons = i == attempt ? action : 0;
            const int left = pass == 1 ? 0 : std::max(0,duration-i);
            sample(e,left);
            const bool permitted = !vanilla && i == attempt && left == 0;
            REQUIRE(bool(fx[port].dodge_velocity) == (permitted && action == os::PAD_L));
            REQUIRE(bool(fx[port].press.buttons) == (permitted && action != os::PAD_L));
        }
    }
    if (!vanilla) {
        for (float invalid : {-1.f, std::numeric_limits<float>::infinity(),
                              std::numeric_limits<float>::quiet_NaN(), 0x1p34f}) {
            Events ev{};
            ev[port] = impact;
            ev[port].present = true;
            ev[port].resolved_knockback = invalid;
            REQUIRE(!adapter.tick(8,pads,ev,fx));
            REQUIRE(adapter.frame()==8);
        }
    }
}
int main() {
    for (int p : {0,1}) for (bool vanilla : {false,true})
        for (unsigned button : {os::PAD_A,os::PAD_X,os::PAD_L})
            for (int i=1; i<=4; ++i) {
                trial(p,0,0,button,i,vanilla);
                trial(p,2.49f,0,button,i,vanilla);
                trial(p,2.5f,1,button,i,vanilla);
                trial(p,4.99f,1,button,i,vanilla);
                trial(p,5,2,button,i,vanilla);
                trial(p,9.99f,3,button,i,vanilla);
                trial(p,10,4,button,i,vanilla);
                trial(p,120,48,button,i,vanilla);
            }
    std::printf("PASS %u hitstun checks\n",checks);
}
