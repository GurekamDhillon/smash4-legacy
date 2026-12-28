// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic action, floor and resolved guard inputs, real adapter history.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
using namespace gameplay;

void exercise(int slot) {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.1f;
    cfg.rules.shield_health = 60.f;
    for (auto& p : cfg.players) p.flick = .7f;
    RuntimeAdapter host;
    mu_net::SessionDescriptor session{};
    session.profile = Profile::Legacy;
    CHECK(host.start(session,cfg));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events actors{};
    for (auto& a : actors) a.present = true;
    auto& e = actors[slot];
    auto& y = pads.player[slot].left_y;
    using A = platform::Action;
    const platform::Window guard{A::Guard,5,true,true,false};
    const platform::Window squat{A::Squat,5,true,false,false};
    Effects fx{};
    auto step = [&](bool pass) {
        CHECK(host.tick(host.frame(),pads,actors,fx));
        CHECK(!fx[1-slot].platform_pass);
        const auto& result = fx[slot].platform_pass;
        CHECK(bool(result) == pass);
        if (result) CHECK(result->vertical == -.5f && result->tilt_age == 0xfe);
    };
    y = -.66f;
    step(false); // stick alone grants nothing
    e.platform_drop = guard;
    e.shield_meter = shield::MeterEvent{shield::MeterTick::Drain,0};
    step(true);
    CHECK(fx[slot].shield_meter && fx[slot].shield_meter->broken == shield::Break::None);
    const auto before_escape = host.frame();
    using R = evade::Request;
    auto check_escape = [&](uint8_t age, bool drops, R want) {
        e.escape = {evade::Window::Guard,3,age,true};
        e.platform_drop->tilt_age = age;
        step(drops);
        CHECK(fx[slot].escape == want && fx[1-slot].escape == R::None);
    };
    y = -.7f;
    check_escape(3,false,R::Spot);
    CHECK(host.restore(before_escape));
    check_escape(4,true,R::None); // identical stick but the spot window has expired
    e.secondary_available = true;
    pads.player[slot].right_x = -1;
    check_escape(4,false,R::Back);
    e.facing = -1;
    check_escape(4,false,R::Forward);
    e.hitlag = true;
    e.shield_meter.reset();
    check_escape(4,false,R::None);
    e.hitlag = false;
    e.secondary_available = false;
    e.facing = 1;
    check_escape(4,true,R::None);
    e.escape.age_y = 3;
    CHECK(!host.tick(host.frame(),pads,actors,fx)); // inconsistent tilt ages
    e.escape = {};
    y = -.66f;
    e.shield_meter.reset();
    e.platform_drop->held_lr = false;
    step(false);
    e.platform_drop = guard;
    e.platform_drop->tilt_age = 6;
    step(false);
    e.platform_drop = guard;
    y = std::nextafter(-.66f,0.f);
    step(false);
    y = -1;
    e.platform_drop->platform = false;
    step(false);
    e.platform_drop = guard;
    e.hitlag = true;
    step(false);
    e.hitlag = false;
    e.dash.conflicting_action = true;
    step(false);
    e.dash.conflicting_action = false;
    step(true);

    e.platform_drop = squat;
    const auto origin = host.frame();
    step(false); // arm
    y = 0;
    e.platform_drop->tilt_age = 255;
    e.hitlag = true;
    step(false);
    e.hitlag = false;
    step(false);
    const auto expiry = host.frame();
    e.platform_drop->platform = false;
    step(false); // predicted solid floor on expiry
    e.platform_drop = squat;
    y = -1;
    for (int i=0;i<3;++i) step(false); // spent latch
    CHECK(host.restore(expiry));
    y = 0;
    step(true); // corrected floor at expiry, no fresh flick
    CHECK(host.restore(origin));
    for (int i=0;i<3;++i) step(false); // corrected away the initial down tilt
    y = -1;
    step(false);
    y = 0;
    e.new_stock = true;
    step(false);
    e.new_stock = false;
    step(false);
    y = -1;
    step(false);
    e.platform_drop->entered = true;
    step(false); // restart
    e.platform_drop->entered = false;
    step(false);
    step(true);
    const auto before = host.frame();
    e.platform_drop->action = static_cast<A>(99);
    CHECK(!host.tick(before,pads,actors,fx) && host.frame() == before);
    session.profile = Profile::Vanilla;
    CHECK(host.start(session));
    e.platform_drop = guard;
    e.escape = {evade::Window::Guard,3,5,true};
    e.secondary_available = true;
    step(false);
    CHECK(fx[slot].escape == R::None);
}
int main() {
    exercise(0);
    exercise(1);
    std::puts("PASS two-seat platform and shield drop eligibility, correction and Vanilla");
}
