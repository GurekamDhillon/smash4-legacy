// SPDX-License-Identifier: GPL-3.0-or-later
// Scripted fighter callbacks plus the real host stun counter, button gate
// and offline tint selector. This does not inspect title states or pixels.
#include "../../game/runtime_adapter.h"
#include "../../game/training.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

using Colors = std::array<Tint,2>;
constexpr int ticks = 9;
using Trace = std::array<Colors,ticks>;

Trace sample(RuntimeAdapter& host, int early, int predicted, int extra) {
    Trace trace{};
    for (int n = 0; n < ticks; ++n) {
        Events events{};
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        for (int i : {0,1}) {
            auto& e = events[i];
            e.present = true;
            if (n == 0) {
                e.damage = DamageTick::Impact;
                e.resolved_knockback = (i == early && i != predicted) ? 5.f : 10.f;
            }
            if (n == 1) e.damage = DamageTick::Frozen;
            if (n == 2) e.damage = DamageTick::Release;
            // A scripted recovery gate can outlast stun by one ordinary tick.
            // The first attempt probes both seats while one remains stunned.
            const int ready = (i == early ? 4 : 6) + extra;
            if (n >= ready || n == 2) e.eligible_press = os::PAD_A;
            if (n == 2 || n == ready) pads.player[i].buttons = os::PAD_A;
        }
        Effects out{};
        CHECK(host.tick(n,pads,events,out));
        for (int i : {0,1}) {
            const auto& fx = out[i];
            const int free = i == early && i != predicted ? 4 : 6;
            const int ready = (i == early ? 4 : 6) + extra;
            const bool stunned = fx.hitstun_ticks > 0;
            const bool available = events[i].eligible_press && !stunned;
            CHECK(stunned == (n < free));
            CHECK(bool(fx.press.buttons) == (n == ready && n >= free));
            const auto color = training_tint(true,stunned,available);
            CHECK(color == (n < free ? Tint::Hitstun : n < ready ? Tint::Normal : Tint::Actionable));
            CHECK(training_tint(false,stunned,available) == Tint::Normal);
            trace[n][i] = color;
        }
    }
    return trace;
}

void transitions(int early, int extra) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    cfg.rules.hitstun_per_knockback = .4f;
    for (auto& p : cfg.players) { p.flick = .7f; p.neutral = .2f; }
    RuntimeAdapter direct, corrected;
    CHECK(direct.start({},cfg) && corrected.start({},cfg));
    const auto oracle = sample(direct, early, -1, extra);
    const auto wrong = sample(corrected, early, early, extra);
    CHECK(wrong[4][early] != oracle[4][early]);
    for (int n=0;n<ticks;++n) CHECK(wrong[n][1-early] == oracle[n][1-early]);
    CHECK(corrected.restore(0));
    CHECK(sample(corrected, early, -1, extra) == oracle);
}
} // namespace

int main() {
    for (int early : {0,1}) for (int extra : {0,1}) transitions(early,extra);
    std::puts("PASS scripted two-seat training tint and corrected replay");
}
