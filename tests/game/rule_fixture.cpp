// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -ffp-contract=off -I runtime/ppc tests/game/rule_fixture.cpp -o rules
// python -B tests/rollback/parameter_test.py ./rules
// The runner generates 23 distinct synthetic rows. No disc data needed.
#include "../../game/rule_binding.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
using namespace gameplay;
unsigned checks, fractional;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
using IDs = std::array<VeteranId,23>;
using Descriptor = mu_net::SessionDescriptor;
using Calibration = std::array<FighterSetup,2>;

void verify(const MatchSetup& cfg, const Descriptor& d, const Parameters& one, const Parameters& two) {
    RuntimeAdapter adapter;
    CHECK(adapter.start(d,cfg));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events event{};
    for (auto& e : event) e.present = true;
    Effects result;
    for (int i : {0,1}) {
        const auto& p = i ? two : one;
        const auto& bound = cfg.players[i].stats;
        CHECK(bound.weight == p.weight && bound.max_jumps == p.max_jumps);
        for (float speed : {-p.dash_max_velocity,0.f,p.dash_max_velocity})
            for (float stick : {-1.f,0.f,.5f,1.f}) for (bool hop : {false,true}) {
                const auto jump = Jump::takeoff(bound,speed,stick,hop);
                const auto h = speed*p.ground_to_air_jump_momentum_multiplier + stick*p.jump_h_initial_velocity;
                CHECK(jump.vx == std::clamp(h,-p.jump_h_max_velocity,p.jump_h_max_velocity));
                CHECK(jump.vy == (hop ? p.hop_v_initial_velocity : p.jump_v_initial_velocity));
            }
    }
    // Exercise all three landing paths on each port. A miss retains the
    // original duration; success truncates only at entry to the action.
    constexpr float Parameters::* fields[]{&Parameters::landingairn_lag,&Parameters::landingairf_lag,
        &Parameters::landingairb_lag,&Parameters::landingairhi_lag,&Parameters::landingairlw_lag};
    for (int j = 0; j < 5; ++j) {
        for (auto& e : event) e.landing = Aerial(j);
        const auto frame = adapter.frame();
        for (int pass : {0,1,2}) {
            if (pass) CHECK(adapter.restore(frame));
            for (auto& pad : pads.player) pad.buttons = pass ? os::PAD_L : 0;
            CHECK(adapter.tick(frame,pads,event,result));
            for (int i : {0,1}) {
                const float raw = (i ? two : one).*fields[j];
                const float half = landing(cfg.players[i].stats,Aerial(j));
                CHECK(raw > 0 && half == raw/2);
                if (pass == 0 && std::trunc(half) != half) ++fractional;
                const bool manual = d.manual_l_cancel & (1u<<i);
                const float expected = manual && !pass ? raw : std::max(1.f,std::trunc(raw/2));
                CHECK(result[i].landing_lag == expected);
                CHECK((result[i].flash.amount > 0) == manual);
                if (manual) CHECK((result[i].flash.g > result[i].flash.r) == bool(pass));
            }
        }
        event = {};
        for (auto& e : event) e.present = true;
        for (auto& pad : pads.player) pad.buttons = 0;
        // Let the manual timing window expire before the next miss.
        for (int t = 0; t < 12; ++t) CHECK(adapter.tick(adapter.frame(),pads,event,result));
    }
    Dodge scalar(cfg.rules);
    for (int n = 0; n < 31; ++n) {
        for (int i : {0,1}) {
            auto& e = event[i];
            e.dodge = n ? DodgeTick::Decay : DodgeTick::Begin;
            e.can_dodge = true;
            e.origin = DodgeOrigin::JumpTakeoff;
            pads.player[i].buttons = os::PAD_R;
            pads.player[i].left_x = i ? -1.f : 1.f;
        }
        CHECK(adapter.tick(adapter.frame(),pads,event,result));
        for (int i : {0,1}) {
            CHECK(result[i].dodge_velocity);
            CHECK(std::abs(result[i].dodge_velocity->x - (i ? -scalar.speed : scalar.speed)) < .00001f);
        }
        scalar.tick(cfg.rules);
    }
    for (auto& e : event) { e.dodge = DodgeTick::Hold; e.contact = DodgeContact::LandFloor; }
    CHECK(adapter.tick(adapter.frame(),pads,event,result));
    CHECK(scalar.land(cfg.rules) == 10);
    for (const auto& f : result) CHECK(f.contact.kind == DodgeLanding::Wavedash && f.contact.lag == 10);
    for (float kb : {0.f,.125f,1.f,12.25f,100.f,500.f}) {
        auto launch = Launch::start(cfg.rules,kb);
        CHECK(launch.speed == kb*.03f && launch.hitstun == kb*.4f);
        for (int t = 0; t < 320; ++t) {
            const auto last = launch;
            launch.tick(cfg.rules);
            CHECK(launch.speed == std::max(0.f,last.speed-.051f));
            CHECK(launch.hitstun == std::max(0.f,last.hitstun-1));
        }
        CHECK(!launch.speed && !launch.hitstun);
    }
}
} // namespace

int main(int argc,char** argv) {
    CHECK(argc == 2);
    std::ifstream stream(argv[1]);
    Table table;
    CHECK(table.load(stream));
    IDs ids;
    // Three unrelated orderings: table row, external ID, lookup position.
    for (size_t i = 0; i < ids.size(); ++i)
        ids[22-i] = {uint8_t(255-7*i),table.fighters[i].code};
    Calibration cfg{};
    for (auto& f : cfg) { f.flick = .7f; f.neutral = .2f; }
    Descriptor d;
    for (int n = 0; n < 23; ++n) {
        const int other = (n+7)%23;
        for (int i : {0,1}) {
            d.players[i].present = true;
            d.players[i].character = uint8_t(255-7*(i ? other : n));
            d.players[i].color = uint8_t(n);
        }
        for (int mask : {1,2}) {
            d.manual_l_cancel = uint8_t(mask);
            const auto bound = veteran_rules(d,table,ids,cfg);
            CHECK(bound);
            verify(*bound,d,table.fighters[n].stats,table.fighters[other].stats);
        }
    }
    CHECK(fractional > 0);
    d.players[1].character = d.players[0].character;
    CHECK(veteran_rules(d,table,ids,cfg));
    auto bad = ids;
    bad[0].character = bad[1].character;
    CHECK(!veteran_rules(d,table,bad,cfg));
    bad = ids;
    bad[1].code = "??";
    CHECK(!veteran_rules(d,table,bad,cfg));
    d.players[0].present = false;
    CHECK(!veteran_rules(d,table,ids,cfg));
    d.players[0].present = true;
    d.players[0].character = 0;
    CHECK(!veteran_rules(d,table,ids,cfg));
    d.players[0].character = d.players[1].character;
    d.profile = Profile::Vanilla;
    CHECK(!veteran_rules(d,table,ids,cfg));
    std::printf("PASS %u checks: 23 parameter rows, both ports, 115 aerial values, %u fractional cases, takeoff, launch and dodge\n",checks,fractional);
}
