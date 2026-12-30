// SPDX-License-Identifier: GPL-3.0-or-later
// Resolved synthetic airborne releases. No guest action IDs or stage data.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace gameplay;
using Axis = AirLaunch::Axis;
using V = influence::Velocity;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
void run(int port, Axis direction, int dx, int dy) {
    MatchSetup setup{};
    setup.rules = {.03f, .4f, .051f, 60, 3, .9f, 10};
    for (auto& p : setup.players) p.flick = .7f;
    mu_net::SessionDescriptor session{};
    session.profile = Profile::Legacy;
    RuntimeAdapter host;
    CHECK(host.start(session,setup));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events events{};
    events[1-port].present = true;
    auto& e = events[port];
    Effects fx{};
    const auto& f = fx[port];
    auto step = [&] {
        CHECK(host.tick(host.frame(),pads,events,fx));
        CHECK(!fx[1-port].decayed_launch && !fx[1-port].launch);
    };
    auto vector = [&](float speed) { return V{dx*speed,dy*speed}; };
    constexpr float kb = 17, v = .03f*kb;
    FighterEvents impact{}, release{}, air{};
    impact.present = release.present = air.present = true;
    impact.damage = DamageTick::Impact;
    impact.resolved_knockback = kb;
    release.damage = DamageTick::Release;
    release.velocity = vector(v);
    release.air_release = FighterEvents::AirRelease{kb,direction};
    air.continue_launch = true;

    e = release; step(); // no pending impact
    CHECK(!f.launch && !f.decayed_launch);
    e = air; step();
    CHECK(!f.decayed_launch);
    e = impact; step();
    e = release; e.air_release.reset(); step();
    CHECK(f.launch == vector(v) && !f.decayed_launch);
    e = air; step();
    CHECK(!f.decayed_launch); // existing release does not opt in

    // The victim keeps the hit through pad replacement. A held replacement
    // stick cannot synthesize SDI, but the next genuine flick still works.
    auto& pad = pads.player[port];
    const auto original = pad;
    const auto replacement = port ? os::PadKind::GameCube : os::PadKind::Pro;
    FighterEvents frozen{};
    frozen.present = frozen.hitlag = frozen.can_sdi = true;
    frozen.damage = DamageTick::Frozen;
    pad.left_x = -1;
    e = impact; step();
    const auto after_hit = host.frame();
    pad = os::Pad{replacement};
    pad.left_x = 1;
    e = frozen; step();
    CHECK(f.shift == crouch::Stick{} && f.hitstun_ticks == 6);
    step();
    CHECK(f.shift == crouch::Stick{});
    pad.left_x = -1;
    step();
    CHECK(f.shift.x == -6 && !f.shift.y);
    pad.left_x = 0;
    e = release; step();
    CHECK(f.launch == vector(v) && f.hitstun_ticks == 6);
    e = air; step();
    CHECK(f.decayed_launch == vector(v-.051f));

    // Correct the predicted replacement to a disconnect on release.
    // Even stale axes in an unplugged local sample must not apply ASDI.
    pad = {};
    pad.kind = os::PadKind::None;
    pad.left_x = pad.right_y = 1;
    e = release; e.secondary_available = true;
    Controls unplugged{};
    unplugged.push(pads);
    CHECK(host.corrected(int(after_hit+1),unplugged,events,fx));
    CHECK(f.launch == vector(v) && f.shift == crouch::Stick{} && f.hitstun_ticks == 6);
    pad = original;
    e = air; step();
    CHECK(f.decayed_launch == vector(v-.051f));

    // A disconnect during freeze and reconnection on release must not
    // discard the pending hit or turn the old stick into a fresh flick.
    CHECK(host.restore(after_hit));
    pad = {}; pad.kind = os::PadKind::None;
    e = frozen; step();
    CHECK(f.shift == crouch::Stick{});
    pad = original;
    e = release; step();
    CHECK(f.launch == vector(v) && f.shift == crouch::Stick{});
    for (int reason=0;reason<3;++reason) {
        e = impact; step();
        e = frozen;
        if (reason==0) e.present = false;
        if (reason==1) e.new_stock = true;
        if (reason==2) e.damage = DamageTick::Interrupt;
        step();
        e = release; step();
        CHECK(!f.launch && !f.decayed_launch);
    }

    auto start = [&] {
        e = impact; step();
        e = release; step();
        CHECK(f.launch == vector(v) && !f.decayed_launch && f.hitstun_ticks==6);
    };
    start();
    const auto origin = host.frame();
    e = air;
    for (int n=0;n<7;++n) {
        e.hitlag = true;
        step();
        CHECK(!f.launch && f.decayed_launch==vector(v) && f.hitstun_ticks==6);
    }
    auto reject = [&](FighterEvents invalid) {
        e = invalid;
        Controls c{};
        c.push(pads);
        const auto before = host.frame();
        CHECK(!host.corrected(int(origin+1),c,events,fx));
        CHECK(host.frame()==before && host.can_restore(origin) && !f.launch && !f.decayed_launch);
    };
    e = release; e.air_release->axis = static_cast<Axis>(99); reject(e);
    e = release; e.air_release->knockback = std::numeric_limits<float>::quiet_NaN(); reject(e);
    e = release; e.air_release->knockback = -1; reject(e);
    e = release; e.velocity = vector(v+.1f); reject(e);
    e = release; e.can_steer = true; reject(e);
    e = release; e.continue_launch = true; reject(e);
    e = release; e.damage = DamageTick::None; reject(e);
    e = air; e.contact = DodgeContact::LandFloor; reject(e);
    e = air; e.dash.grounded = true; reject(e);
    e = air; e.dash.dash_attack = true; reject(e);
    e = air; e.damage = DamageTick::Impact; reject(e);

    e = air;
    Controls correction{};
    correction.push(pads);
    CHECK(host.corrected(int(origin+1),correction,events,fx));
    float speed = v-.051f;
    CHECK(f.decayed_launch==vector(speed) && f.hitstun_ticks==5);
    for (int n=1;n<16 && speed>0;++n) {
        e.hitlag = n==2;
        if (!e.hitlag) speed = std::max(0.f,speed-.051f);
        step();
        CHECK(!f.launch && f.decayed_launch==vector(speed));
    }
    CHECK(speed==0);
    step();
    CHECK(!f.decayed_launch); // emit the last zero once, then release ownership

    for (int reason=0;reason<6;++reason) {
        start();
        e = {};
        e.present = reason!=0;
        if (reason==1) e.new_stock = true;
        if (reason==2) e.damage = DamageTick::Interrupt;
        if (reason==3) e.contact = DodgeContact::LandFloor;
        if (reason==4) e.damage = DamageTick::Impact;
        // Last case omits the opt-in on an otherwise ordinary frame.
        step();
        CHECK(!f.decayed_launch);
        e = air; step();
        CHECK(!f.decayed_launch);
    }
    setup.rules.launch_speed_decay = .05f;
    CHECK(host.start(session,setup));
    e = release;
    CHECK(!host.tick(0,pads,events,fx) && !host.frame());
    session.profile = Profile::Vanilla;
    CHECK(host.start(session));
    for (auto event : {impact,release,air}) {
        e = event; step();
        CHECK(!f.launch && !f.decayed_launch && !f.impact && !f.hitstun_ticks);
    }
}

void directional(int port, int sign, bool steer) {
    MatchSetup setup{};
    setup.rules = {.03f, .4f, .051f, 60, 3, .9f, 10};
    for (auto& p : setup.players) p.flick = .7f;
    mu_net::SessionDescriptor session{};
    session.profile = Profile::Legacy;
    RuntimeAdapter host;
    CHECK(host.start(session,setup));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events events{};
    events[1-port].present = true;
    Effects fx{};
    auto& e = events[port];
    auto& pad = pads.player[port];
    const auto& f = fx[port];
    auto step = [&] {
        CHECK(host.tick(host.frame(),pads,events,fx));
        CHECK(!fx[1-port].decayed_launch && !fx[1-port].launch);
    };
    e.present = true;
    e.damage = DamageTick::Impact;
    e.resolved_knockback = 100;
    step();
    const auto at = host.frame();
    FighterEvents release{}, air{};
    release.present = air.present = true;
    release.damage = DamageTick::Release;
    release.velocity = {2.4f,1.8f};
    release.air_release = FighterEvents::AirRelease{100,Axis::Directional};
    release.can_steer = steer;
    air.continue_launch = true;

    // Predict no steering. Replace the release and its six descendants.
    e = release;
    step();
    CHECK(f.launch == release.velocity);
    e = air;
    for (int i = 0; i < 6; ++i) step();
    pad.left_x = -.6f*sign;
    pad.left_y = .8f*sign;
    Controls pushed{};
    pushed.push(pads);
    auto refuse = [&](FighterEvents bad) {
        e = bad;
        CHECK(!host.corrected(int(at+1),pushed,events,fx));
        CHECK(host.frame() == at+7 && host.can_restore(at) && !f.launch && !f.decayed_launch);
    };
    e = release; e.velocity.x = std::numeric_limits<float>::infinity(); refuse(e);
    e = release; e.velocity.y = std::numeric_limits<float>::quiet_NaN(); refuse(e);
    e = release; e.velocity = {3,1}; refuse(e);
    e = release; e.velocity = {}; refuse(e);
    e = release; e.hitlag = true; refuse(e);
    e = release; e.contact = DodgeContact::LandFloor; refuse(e);
    e = release; e.special = SpecialPhase::After; refuse(e);
    e = release; e.air_release->knockback = 5; refuse(e);

    // Full perpendicular input rotates the pre-DI unit vector once by
    // +/-18 degrees. No steering uses that same incoming vector unchanged.
    constexpr double c18 = .9510565162951536, s18 = .30901699437494745;
    const double x = steer ? .8*c18 - sign*.6*s18 : .8;
    const double y = steer ? .6*c18 + sign*.8*s18 : .6;
    auto compare = [&](V actual, double speed) {
        CHECK(std::abs(actual.x - x*speed) < 1.e-5 && std::abs(actual.y - y*speed) < 1.e-5);
    };
    e = release;
    CHECK(host.corrected(int(at+1),pushed,events,fx));
    CHECK(f.launch && !f.decayed_launch);
    const auto chosen = *f.launch;
    compare(chosen,3);
    e = air;
    std::array<V,7> trace{};
    const auto start = host.frame();
    for (int pass : {0,1}) {
        if (pass) CHECK(host.restore(start));
        V last = chosen;
        int live = 0;
        for (int i = 0; i < 7; ++i) {
            e.hitlag = i==0 || i==3;
            // Subsequent pad changes cannot steer again.
            pad.left_x = pass ? 1.f : -1.f;
            pad.left_y = 0;
            step();
            CHECK(!f.launch && f.decayed_launch);
            if (e.hitlag) CHECK(*f.decayed_launch == last);
            else ++live;
            compare(*f.decayed_launch,3.-.051*live);
            CHECK(f.hitstun_ticks == 40-live);
            last = *f.decayed_launch;
            if (pass) CHECK(last == trace[i]);
            else trace[i] = last;
        }
    }
    for (int i = 5; i < 59; ++i) step();
    CHECK(f.decayed_launch == V{});
    step();
    CHECK(!f.decayed_launch);
    session.profile = Profile::Vanilla;
    CHECK(host.start(session));
    e = {}; e.present = true; e.damage = DamageTick::Impact;
    for (auto tick : {e,release,air}) {
        e = tick; step();
        CHECK(!f.launch && !f.decayed_launch && !f.impact);
    }
}
}
int main() {
    for (int p : {0,1}) {
        for (int sign : {-1,1}) for (bool steer : {false,true}) directional(p,sign,steer);
        run(p,Axis::Right,1,0);
        run(p,Axis::Left,-1,0);
        run(p,Axis::Up,0,1);
        run(p,Axis::Down,0,-1);
    }
    std::puts("PASS two-seat directional DI and cardinal launches, seven-step correction, expiry, refusal and Vanilla");
}
