// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic guard callbacks and collision normals, no controller or renderer.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace gameplay;
using namespace gameplay::shield;
unsigned checks;
void check(bool ok, int line) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "shield check failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(...) check((__VA_ARGS__), __LINE__)
constexpr Stick flat{0,1};
constexpr Event impact{Tick::Impact, {}, 10};
constexpr Event frozen{Tick::Frozen, flat};
constexpr Event release{Tick::Release, flat};
bool close(float a, float b) { return std::abs(a-b) < .00001f; }

void reference() {
    Reaction r;
    CHECK(r.step(frozen,1,true) == Result{});
    CHECK(r.step(release,1,true) == Result{});
    CHECK(r.step(impact,1,true).stun == 16.25f);
    CHECK(r.step(frozen,1,true) == Result{}); // stale on entry
    CHECK(close(r.step(frozen,-1,true).shift.x,-3.96f));
    CHECK(r.step(frozen,-1,true) == Result{});
    CHECK(close(r.step(release,-1,false).shift.x,-1.98f));
    CHECK(r.step(release,-1,true) == Result{}); // consumed once
    CHECK(close(*r.step({Tick::Impact,{},10,1},0,true).stun,6.5f));
    CHECK(r.step(frozen,.699f,true) == Result{});
    CHECK(close(r.step(frozen,.7f,true).shift.x,2.772f));
    CHECK(r.step(frozen,.28f,true) == Result{}); // dead zone permits a new edge
    CHECK(close(r.step(frozen,.7f,true).shift.x,2.772f));
    CHECK(r.step({Tick::None},0,true) == Result{});
    CHECK(r.step(release,1,true) == Result{});
    for (float sign : {-1.f,1.f}) {
        for (int age = 0; age < 7; ++age) {
            r.step(impact,0,true);
            for (int i = 0; i < age; ++i)
                CHECK(r.step(frozen,sign*.29f,true) == Result{});
            CHECK(close(r.step(frozen,sign,true).shift.x, age < 4 ? sign*3.96f : 0.f));
            CHECK(r.step(frozen,sign,true) == Result{});
            CHECK(close(r.step(release,sign,false).shift.x,sign*1.98f));
        }
        r.step(impact,0,true);
        CHECK(r.step(frozen,sign,false) == Result{});
        CHECK(r.step({Tick::Frozen},sign,true) == Result{}); // off the edge
        auto result = r.step({Tick::Release},sign,true);
        CHECK(result.released && result.shift == Stick{});
        for (Stick normal : {flat, Stick{-.6f,.8f}, Stick{.6f,.8f}}) {
            r.step(impact,0,true);
            for (Tick phase : {Tick::Frozen,Tick::Release}) {
                const auto v = r.step({phase,normal},sign,true).shift;
                CHECK(close(v.x*normal.x + v.y*normal.y,0.f));
                CHECK(close(v.x*normal.y - v.y*normal.x,sign*(phase == Tick::Frozen ? 3.96f : 1.98f)));
            }
        }
    }
}

MatchSetup setup() {
    MatchSetup cfg;
    cfg.rules.air_dodge_speed = 3;
    cfg.rules.air_dodge_decay = .9f;
    cfg.rules.air_dodge_landing_lag = 10;
    for (auto& p : cfg.players) p.flick = .7f;
    return cfg;
}
void rejection_and_reset() {
    RuntimeAdapter a;
    Events events{};
    auto& e = events[0];
    e.present = true;
    driver::Pads pads{{{os::PadKind::Pro}, {}}};
    Effects out;
    CHECK(a.start({},setup()));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (Event bad : {Event{Tick::Impact,{},-1}, Event{Tick::Impact,{},10,nan},
                      Event{Tick::Impact,{},10,1.01f}, Event{Tick::Frozen,Stick{1,0}},
                      Event{Tick::Release,Stick{0,-1}}, Event{Tick::Frozen,Stick{nan,1}},
                      Event{Tick::Frozen,Stick{1,1}}, Event{Tick(99)}}) {
        e.guard = bad;
        CHECK(!a.tick(0,pads,events,out) && !a.frame());
    }
    e.damage = DamageTick::Impact;
    e.guard = impact;
    CHECK(!a.tick(0,pads,events,out) && !a.frame());
    mu_net::SessionDescriptor vanilla{};
    vanilla.profile = Profile::Vanilla;
    CHECK(a.start(vanilla));
    CHECK(a.tick(0,pads,events,out) && out[0].guard == Result{} && !out[0].impact);
    e.damage = DamageTick::None;
    pads.player[0].left_x = 1;
    for (int reset = 0; reset < 3; ++reset) {
        CHECK(a.start({},setup()));
        e.new_stock = false;
        e.guard = impact;
        CHECK(a.tick(0,pads,events,out) && out[0].guard.stun);
        e.guard = release;
        if (reset == 0) e.new_stock = true;
        if (reset == 1) pads.player[0].kind = os::PadKind::GameCube;
        if (reset == 2) CHECK(a.start({},setup()));
        CHECK(a.tick(a.frame(),pads,events,out) && out[0].guard == Result{});
    }
}

void meter_test(int port) {
    Meter m;
    CHECK(m.update({MeterTick::Hit,0},10).health == 51);
    CHECK(m.update({MeterTick::Hit,1},10).health == 44);
    CHECK(close(m.update({MeterTick::Drain,1},0).health,43.72f));
    CHECK(close(m.update({MeterTick::Drain,0},0).health,43.706f));
    CHECK(close(m.update({MeterTick::Recover},0).health,43.776f));
    for (int n=0;n<300;++n) m.update({MeterTick::Recover},0);
    CHECK(m.health == 60);
    CHECK(close(m.update({MeterTick::DrainAndHit,1},10).health,52.72f));
    m.health = 9;
    CHECK(m.update({MeterTick::Hit},10) == MeterResult{0});
    CHECK(m.update({MeterTick::DrainAndHit},10) == MeterResult{0,Break::Depleted});
    CHECK(m.update({MeterTick::Hit},10) == MeterResult{30,Break::Struck});

    RuntimeAdapter a;
    auto cfg = setup();
    cfg.rules.shield_health = 60;
    CHECK(a.start({},cfg));
    driver::Pads pads{{{os::PadKind::Pro},{os::PadKind::GameCube}}};
    Events ev{};
    Effects out{};
    auto& e = ev[port];
    e.present = ev[1-port].present = true;
    auto tick = [&]() {
        CHECK(a.tick(a.frame(),pads,ev,out));
        CHECK(!out[1-port].shield_meter);
        return out[port].shield_meter;
    };
    e.shield_meter = MeterEvent{MeterTick::Hit};
    CHECK(!a.tick(0,pads,ev,out) && !a.frame()); // missing guard callback
    e.guard = impact;
    CHECK(tick() == MeterResult{51});
    for (int i=0; i<7; ++i) tick();
    CHECK(a.restore(1));
    e.guard = {};
    e.shield_meter.reset();
    CHECK(!tick());
    pads.player[port].kind = os::PadKind::GamePad;
    e.shield_meter = MeterEvent{MeterTick::Recover};
    CHECK(tick() == MeterResult{51.07f}); // survives controller changes
    for (int i=0; i<4; ++i) tick();
    e.guard = {Tick::Impact,{},100};
    e.shield_meter = MeterEvent{MeterTick::Hit};
    CHECK(tick() == MeterResult{30,Break::Struck} && a.frame() == 8);
    CHECK(out[port].guard == Result{});
    e.guard = {};
    e.new_stock = true;
    e.shield_meter = MeterEvent{MeterTick::Recover};
    CHECK(tick() == MeterResult{60});
    e.new_stock = false;
    for (const auto bad : {MeterEvent{MeterTick::Drain,-1}, MeterEvent{MeterTick(99)},
                           MeterEvent{MeterTick::Recover,1}, MeterEvent{MeterTick::Drain,1.01f},
                           MeterEvent{MeterTick::Drain,std::numeric_limits<float>::quiet_NaN()}}) {
        e.shield_meter = bad;
        CHECK(!a.tick(9,pads,ev,out) && a.frame()==9);
    }
    e.shield_meter = MeterEvent{MeterTick::Drain};
    e.dodge = DodgeTick::Begin;
    CHECK(!a.tick(9,pads,ev,out) && a.frame()==9);
    e.dodge = DodgeTick::None;
    e.landing = Aerial::Neutral;
    CHECK(!a.tick(9,pads,ev,out) && a.frame()==9);
    e.landing.reset();
    e.guard = impact;
    e.shield_meter = MeterEvent{MeterTick::Hit};
    CHECK(tick() == MeterResult{51});
    CHECK(tick() == MeterResult{42});
    e.guard = {Tick::Impact,{},60,1};
    e.shield_meter = MeterEvent{MeterTick::Hit,1};
    CHECK(tick() == MeterResult{0} && out[port].guard.stun);
    // Restore an armed reaction at exactly zero for every break path.
    for (auto cause : {MeterTick::Hit, MeterTick::DrainAndHit, MeterTick::Drain}) {
        CHECK(a.frame() == 12 || a.restore(12));
        pads.player[port].buttons = os::PAD_A;
        pads.player[port].left_x = 0;
        e.eligible_press = os::PAD_A;
        e.guard = cause == MeterTick::Drain ? Event{} : impact;
        e.shield_meter = MeterEvent{cause};
        const auto broken = cause == MeterTick::Hit ? MeterResult{30,Break::Struck}
                                                    : MeterResult{0,Break::Depleted};
        CHECK(tick() == broken);
        CHECK(out[port].guard == Result{} && !out[port].press.buttons);
        e.shield_meter.reset();
        e.can_sdi = true;
        pads.player[port].left_x = 1;
        for (auto callback : {frozen,release}) {
            e.guard = callback;
            CHECK(!tick() && out[port].guard == Result{});
        }
    }
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Vanilla;
    CHECK(a.start(d));
    e.guard = impact;
    e.shield_meter = MeterEvent{MeterTick::Hit};
    CHECK(!tick() && out[port].guard == Result{});
}

void rewind(int victim) {
    RuntimeAdapter a;
    CHECK(a.start({},setup()));
    Controls controls, saved;
    constexpr float x[] = {0,.5f,.7f,.7f,-1,0,-.69f,.8f};
    constexpr float expected[] = {0,0,2.772f,0,-3.96f,0,0,1.584f};
    auto frame = [&](int n, bool wrong) {
        driver::Pads pads{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
        auto& p = pads.player[victim];
        p.left_x = wrong ? -x[n] : x[n];
        p.left_y = 1; // radial magnitude and C-stick do not drive shield SDI
        p.right_x = -1;
        p.buttons = n == 2 ? os::PAD_A : 0u;
        pads.player[1-victim].buttons = p.buttons;
        Events events{};
        auto& e = events[victim];
        e.present = e.secondary_available = true;
        e.guard = !n ? impact : n == 7 ? release : frozen;
        e.hitlag = e.can_sdi = n != 7;
        e.eligible_press = os::PAD_A;
        auto& other = events[1-victim];
        other.present = true;
        other.eligible_press = os::PAD_A;
        controls.push(pads,{events[0].hitlag, events[1].hitlag});
        Effects out{};
        CHECK(a.corrected(n+1,controls,events,out));
        const auto& v = out[victim];
        CHECK(!v.press.buttons && !v.launch && !v.impact && v.shift == Stick{});
        CHECK(v.guard.released == (n == 7) && v.guard.stun.has_value() == (n == 0));
        CHECK(close(v.guard.shift.x,wrong ? -expected[n] : expected[n]) && v.guard.shift.y == 0);
        CHECK(out[1-victim].guard == Result{} && out[1-victim].press.buttons == p.buttons);
        return v.guard;
    };
    frame(0,false);
    saved = controls;
    Result reference[8]{};
    for (int i=1; i<=7; ++i) reference[i] = frame(i,false);
    controls = saved;
    for (int i=1; i<=7; ++i) frame(i,true);
    controls = saved;
    for (int i=1; i<=7; ++i) CHECK(frame(i,false) == reference[i]);
}
}

int main() {
    reference();
    rejection_and_reset();
    meter_test(0);
    meter_test(1);
    rewind(0);
    rewind(1);
    std::printf("PASS %u shield checks, both ports and seven-frame corrections\n", checks);
}
