// SPDX-License-Identifier: GPL-3.0-or-later
// Supply private rows with tools/aerial_status.py. Only the event inputs
// are simulated. Never infer a fighter pass or a frame timing from this.
#include "../../game/aerial_entry.h"
#include "../../game/runtime_adapter.h"
#include <iostream>

namespace {
using namespace gameplay;
using Row = std::array<float,5>;

bool check(Row lag, unsigned side, bool pellet, int slot, bool vanilla) {
    MatchSetup config{};
    config.rules.air_dodge_speed = 3;
    config.rules.air_dodge_decay = .9f;
    config.rules.air_dodge_landing_lag = 10;
    for (auto& player : config.players) {
        player.flick = .7f;
        player.neutral = .2f;
        auto& p = player.stats;
        p.landingairn_lag = lag[0];
        p.landingairf_lag = lag[1];
        p.landingairb_lag = lag[2];
        p.landingairhi_lag = lag[3];
        p.landingairlw_lag = lag[4];
    }
    mu_net::SessionDescriptor session{};
    session.profile = vanilla ? Profile::Vanilla : Profile::Legacy;
    RuntimeAdapter adapter;
    if (!adapter.start(session, config)) return false;
    const auto route = pellet ? AirRoute::PelletSequence : AirRoute::Common;
    const AerialEntry committed{route, 0x34, pellet ? 0x160u : 0x18u, 0x68+side, 0x6d+side, true, true};
    driver::Pads pads{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
    Events events{};
    Effects effects{};
    events[0].present = events[1].present = true;
    if (!adapter.tick(0,pads,events,effects)) return false;
    for (int attempt = 0; attempt < 10; ++attempt) {
        auto edge = committed;
        switch (attempt) {
        case 1: edge.to = 0x16; edge.flag_at_decision = false; break;
        case 2: edge.flag_at_decision = false; break;
        case 3: edge.grounded = false; break;
        case 4: edge.from = edge.to; break;
        case 5: ++edge.landing_motion; break;
        case 6: edge.route = AirRoute::Unknown; break;
        case 7: edge.to = 0xe; break;
        case 8: edge.route = AirRoute::PelletSequence; edge.to = 0x18; break;
        }
        const bool eligible = !pellet && (attempt == 0 || attempt == 9);
        if (attempt && !adapter.restore(1)) return false;
        for (int frame = 1; frame <= 7; ++frame) {
            events[slot].landing.reset();
            if (frame == 6) {
                auto event = aerial_entry(edge);
                if (bool(event) != eligible || (event && *event != static_cast<Aerial>(side))) return false;
                events[slot].landing = event;
            }
            if (!adapter.tick(frame,pads,events,effects)) return false;
            if (effects[1-slot].landing_lag) return false;
            auto value = effects[slot].landing_lag;
            if (bool(value) != (frame == 6 && eligible && !vanilla)) return false;
            if (value && *value != std::max(1.f,std::floor(lag[side]/2))) return false;
        }
    }
    return true;
}
} // namespace

int main() {
    for (int fighter = 0; fighter < 5; ++fighter) {
        Row lag{};
        for (auto& v : lag) if (!(std::cin >> v) || !(v >= 1 && v <= 255)) return 2;
        for (unsigned side = 0; side < 5; ++side)
            for (int slot : {0,1})
                for (bool vanilla : {false,true})
                    if (!check(lag, side, !fighter && !side, slot, vanilla)) return 1;
    }
    char extra;
    if (std::cin >> extra) return 2;
    std::cout << "branches=1000 restores=900 gameplay_accepted=0\n";
}
