// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic source boundaries only. No fighter data, queue or guest writes.
#include "../../game/attack_modifiers.h"
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {
using gameplay::attack::Modifier;
using gameplay::attack::select;
using Profile = mu_net::GameplayProfile;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failure at %d\n",__LINE__); std::exit(1); } } while (0)

void rage_off() {
    // Same unstaled attack and target. The supplied low/high stock results
    // deliberately differ. No percent curve is assumed by this fixture.
    for (float stock : {80.f, 97.f}) {
        CHECK(select(Profile::Legacy,Modifier::GlobalRage,80,stock) == 80);
        CHECK(select(Profile::Vanilla,Modifier::GlobalRage,80,stock) == stock);
    }
}

void fresh_bonus_off() {
    for (auto profile : {Profile::Legacy,Profile::Vanilla}) {
        const bool legacy = profile == Profile::Legacy;
        const auto damage = select(profile,Modifier::FreshBonus,10,11);
        CHECK(damage == (legacy ? 10 : 11));
        // An invented downstream calculation demonstrates why the resolver
        // must consume the selected damage before deriving knockback.
        const float base = *damage * 4;
        CHECK(select(profile,Modifier::FreshBonus,base,base+3) == (legacy ? 40 : 47));
        // A repeated move uses the restored queue's own penalty instead.
        CHECK(select(profile,Modifier::Staling,10,8) == 8);
        CHECK(select(profile,Modifier::Staling,40,35) == 35);
        CHECK(select(profile,Modifier::FreshBonus,10,11) == damage);
    }
}

void fighter_scaling_survives() {
    // Even a fighter-specific boost with the same numbers as a global
    // boost must survive. Lucario's Aura is a separate source.
    for (float aura : {75.f, 97.f}) {
        const auto scaled = select(Profile::Legacy,Modifier::FighterSpecific,80,aura);
        CHECK(scaled == aura);
        CHECK(select(Profile::Legacy,Modifier::GlobalRage,*scaled,110) == aura);
        CHECK(select(Profile::Legacy,Modifier::Other,*scaled,110) == 110);
    }
    CHECK(!select(Profile::Legacy,Modifier::Unresolved,80,110));
    CHECK(select(Profile::Vanilla,Modifier::Unresolved,80,110) == 110);
    CHECK(!select(Profile::Legacy,static_cast<Modifier>(99),80,110));
    CHECK(!select(static_cast<Profile>(99),Modifier::GlobalRage,80,110));
    const auto retained = select(Profile::Legacy,Modifier::FreshBonus,-0.f,1.f);
    CHECK(retained && std::bit_cast<std::uint32_t>(*retained) == 0x80000000u);
}
}

int main() {
    rage_off();
    fresh_bonus_off();
    fighter_scaling_survives();
    std::puts("PASS rage-off, fresh-bonus-off, staling, fighter scaling and Vanilla selection, gameplay_accepted=0");
}
