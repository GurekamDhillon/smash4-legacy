// SPDX-License-Identifier: GPL-3.0-or-later
// Independent of game data. Supply 58 base rows and 23 veteran target rows on
// stdin. Only scripted fighter events enter RuntimeAdapter, never a live game.
// From the project root, with two locally generated audits in private/:
// clang++ -std=c++20 -O2 -ffp-contract=off -I runtime/ppc tests/game/roster_pairs.cpp -o private/pairs.exe
// python tests/game/roster_landings.py --pairs private/pairs.exe private/roster.json private/moves.json
// All 25 direction combinations, both controller orders, four manual settings and Vanilla.
#include "../../game/runtime_adapter.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <iostream>

namespace {
using namespace gameplay;
using Row = std::array<float,5>;
constexpr int native_count = 58, veteran_count = 23;
using Rows = std::array<Row,native_count + veteran_count>;

void configure(FighterSetup& f, const Row& row) {
    f.flick = .7f;
    f.neutral = .2f;
    f.stats.landingairn_lag = row[0];
    f.stats.landingairf_lag = row[1];
    f.stats.landingairb_lag = row[2];
    f.stats.landingairhi_lag = row[3];
    f.stats.landingairlw_lag = row[4];
}

// A partially mapped fighter must never get one frame on success and
// zero on a manual miss. Reject both seats atomically, before rewinding.
bool reject_lag(Row row, int side, int port, bool manual, float invalid) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.f;
    configure(cfg.players[1-port],row);
    row[side] = invalid;
    configure(cfg.players[port],row);
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Legacy;
    d.manual_l_cancel = manual ? 3 : 0;
    RuntimeAdapter adapter;
    if (!adapter.start(d,cfg)) return false;
    Events ev{};
    ev[0].present = ev[1].present = true;
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Effects fx{};
    if (!adapter.tick(0,pads,ev,fx) || !adapter.tick(1,pads,ev,fx)) return false;
    const auto picture = adapter.picture();
    ev[0].landing = ev[1].landing = static_cast<Aerial>(side);
    if (adapter.tick(2,pads,ev,fx) || fx[0].landing_lag || fx[1].landing_lag) return false;
    Controls pushed{};
    for (auto& cancel : pushed.l_cancel) cancel.configure(manual);
    pushed.push(pads);
    if (adapter.corrected(2,pushed,ev,fx) || adapter.frame()!=2 ||
        adapter.picture().id!=picture.id || !adapter.can_restore(1) ||
        fx[0].landing_lag || fx[1].landing_lag) return false;
    ev[port].landing.reset();
    return adapter.corrected(2,pushed,ev,fx) && fx[1-port].landing_lag && !fx[port].landing_lag;
}

// Test opposing outcomes. P1 holds from tick zero (late) or releases and
// represses. P2 presses on tick one (last valid tick) or never presses.
bool run(const Row& p1, const Row& p2, int side1, int side2, int mask, bool swap) {
    const bool vanilla = mask < 0;
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.f;
    cfg.rules.air_dodge_decay = .9f;
    cfg.rules.air_dodge_landing_lag = 10;
    configure(cfg.players[0],p1);
    configure(cfg.players[1],p2);
    mu_net::SessionDescriptor d{};
    d.profile = vanilla ? Profile::Vanilla : Profile::Legacy;
    d.manual_l_cancel = vanilla ? 0 : mask;
    RuntimeAdapter adapter;
    if (!adapter.start(d,cfg)) return false;
    Events ev{};
    ev[0].present = ev[1].present = true;
    driver::Pads pads{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
    if (swap) std::swap(pads.player[0],pads.player[1]);
    auto shoulder = [&](int port, bool down) {
        auto& p = pads.player[port];
        if (p.kind == os::PadKind::GameCube) p.left_trigger = down ? .80f : 0.f;
        else p.buttons = down ? os::PAD_ZL : 0;
    };
    shoulder(0,true);
    Effects fx{};
    if (!adapter.tick(0,pads,ev,fx)) return false;
    const auto baseline = adapter.picture();
    RuntimeAdapter::Tints tint{};
    for (int pass = 0; pass < 3; ++pass) {
        const auto old = adapter.picture();
        if (pass && !adapter.restore(1)) return false;
        const bool change = pass == 1;
        for (int tick = 1; tick <= 7; ++tick) {
            shoulder(0,!change || tick != 1);
            shoulder(1,!change);
            ev[0].landing.reset();
            ev[1].landing.reset();
            if (tick == 7) {
                ev[0].landing = static_cast<Aerial>(side1);
                ev[1].landing = static_cast<Aerial>(side2);
            }
            if (!adapter.tick(tick,pads,ev,fx)) return false;
            for (const auto& f : fx)
                if ((tick < 7 || vanilla) && (f.landing_lag || f.flash != LCancelFlash{}))
                    return false;
        }
        if (pass && adapter.tints(old,tint)) return false;
        if (!adapter.tints(baseline,tint) || tint != RuntimeAdapter::Tints{}) return false;
        if (!adapter.tints(adapter.picture(),tint)) return false;
        for (int i = 0; i < 2; ++i) {
            if (tint[i] != fx[i].flash) return false;
            if (vanilla) continue;
            const bool manual = (mask & (1 << i)) != 0;
            const bool hit = i == 0 ? change : !change;
            const float full = i == 0 ? p1[side1] : p2[side2];
            const float expect = manual && !hit ? full : std::max(1.f,std::floor(full/2));
            if (fx[i].landing_lag != expect) return false;
            if (!manual && tint[i] != LCancelFlash{}) return false;
            if (manual && (!(tint[i].amount > 0) ||
                !(hit ? tint[i].g > tint[i].r : tint[i].r > tint[i].g))) return false;
        }
    }
    return true;
}
} // namespace

int main() {
    Rows rows;
    for (auto& row : rows)
        for (auto& value : row)
            if (!(std::cin >> value) || !(value >= 1 && value <= 255)) return 2;
    char extra;
    if (std::cin >> extra) return 2;
    for (const auto& row : rows)
        for (int side=0; side<5; ++side)
            for (int port : {0,1}) for (bool manual : {false,true})
                for (float invalid : {0.f,.5f,255.5f})
                    if (!reject_lag(row,side,port,manual,invalid)) {
                        std::fprintf(stderr,"Bad landing duration %.1f on side %d port %d\n",invalid,side,port);
                        return 1;
                    }
    Row edges{1,255,1,255,1};
    if (!run(edges,edges,0,1,3,false)) return 1;
    unsigned cases = 0;
    for (const auto& p1 : rows)
        for (const auto& p2 : rows)
            for (int side1 = 0; side1 < 5; ++side1)
                for (int side2 = 0; side2 < 5; ++side2)
                    for (bool swap : {false,true})
                        for (int mask = -1; mask < 4; ++mask) {
                            if (!run(p1,p2,side1,side2,mask,swap)) {
                                std::fprintf(stderr,"Mismatch in case %u\n", cases);
                                return 1;
                            }
                            ++cases;
                        }
    std::printf("pairs=%zu cases=%u restores=%u gameplay_accepted=0\n",
                rows.size()*rows.size(),cases,2*cases);
}
