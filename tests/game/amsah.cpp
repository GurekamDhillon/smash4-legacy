// SPDX-License-Identifier: GPL-3.0-or-later
// Combined synthetic Amsah inputs, not a collision model. A release shift
// never supplies its own floor. The host must report actual tumble contact.
#include "../../game/runtime_adapter.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace gameplay;
namespace {
int checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr, "failure %d\n", __LINE__); std::exit(1); } } while (0)
constexpr int impact = 45, release = 49, floor_tick = 50;
struct Route {
    int edge;
    bool success;
    int prior = -1;
    bool floor = true;
    bool secondary = true;
};
MatchSetup setup() {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.1f;
    cfg.rules.air_dodge_decay = .9f;
    cfg.rules.air_dodge_landing_lag = 10;
    cfg.rules.hitstun_per_knockback = .4f;
    for (auto& p : cfg.players) {
        p.flick = .7f;
        p.neutral = .2f;
        p.jump_buttons = os::PAD_X;
    }
    return cfg;
}

struct Sample {
    driver::Pads pads{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
    Events events{};
};
Sample sample(int n, const Route (&routes)[2]) {
    Sample s;
    for (int i = 0; i < 2; ++i) {
        auto& p = s.pads.player[i];
        auto& e = s.events[i];
        const auto& r = routes[i];
        e.present = true;
        e.facing = i ? -1 : 1;
        if (n == r.edge || n == r.prior) p.buttons = i ? os::PAD_L : os::PAD_R;
        e.defense.pressure = p.buttons ? 1.f : 0.f;
        if (n == impact) {
            e.damage = DamageTick::Impact;
            e.damage_points = 3;
            e.base_knockback = 100;
            e.resolved_knockback = 100;
            e.hitlag = true;
        } else if (n > impact && n < release) {
            e.damage = DamageTick::Frozen;
            e.can_sdi = e.hitlag = true;
        } else if (n == release) {
            e.damage = DamageTick::Release;
            e.velocity = {i ? -3.f : 3.f, 0.f};
            e.can_steer = true;
            e.secondary_available = r.secondary;
            p.left_y = 1.f;   // steer both outward launches upward
            p.right_y = -1.f; // independently shift down with C-stick
        } else if (n == floor_tick && r.floor) {
            e.defense.contact = tech::Contact{tech::Surface::Floor};
        }
    }
    return s;
}
void verify(int n, const Route (&routes)[2], const Effects& out) {
    for (int i = 0; i < 2; ++i) {
        const auto& r = routes[i];
        const auto& f = out[i];
        CHECK(bool(f.impact) == (n == impact));
        if (f.impact) CHECK(f.impact->hitlag == 4 && f.impact->knockback == 100);
        CHECK(bool(f.launch) == (n == release));
        if (n == release) {
            CHECK(f.shift == crouch::Stick{0, r.secondary ? -3.f : 3.f});
            // 18 degrees off horizontal (full perpendicular main stick).
            CHECK(std::abs(f.launch->x - (i ? -2.8531695f : 2.8531695f)) < .00001f);
            CHECK(std::abs(f.launch->y - .927051f) < .00001f);
        } else CHECK(f.shift == crouch::Stick{});
        CHECK(bool(f.defense.contact) == (n == floor_tick && r.floor));
        if (f.defense.contact) {
            CHECK(f.defense.contact->action == (r.success ? tech::Action::InPlace : tech::Action::MissFloor));
            CHECK(f.defense.contact->facing == (i ? -1 : 1));
        }
        CHECK(f.hitstun_ticks == (n < impact ? 0 : n < floor_tick ? 40 : r.success ? 0 : 39));
    }
}

void run(const Route (&routes)[2], bool replay = false) {
    RuntimeAdapter a;
    CHECK(a.start({},setup()));
    Controls controls{}, saved{};
    Effects out{};
    const Route wrong[2]{{-1,false,-1,true,false}, {release,true}};
    auto tick = [&](int n, const Route (&r)[2]) {
        const auto s = sample(n,r);
        controls.push(s.pads,{s.events[0].hitlag,s.events[1].hitlag});
        CHECK(a.corrected(n+1,controls,s.events,out));
        verify(n,r,out);
    };
    for (int n = 0; n < impact; ++n) tick(n,routes);
    saved = controls;
    if (replay) {
        // First receive a bad prediction from impact onwards. Restore
        // controls alongside the adapter and correct both seats together.
        for (int n = impact; n <= floor_tick; ++n) tick(n,wrong);
        controls = saved;
    }
    for (int n = impact; n <= floor_tick; ++n) tick(n,routes);
    CHECK(a.frame() == floor_tick + 1);
}
}
int main() {
    // Opposite input ages on the same floor sample.
    run({{floor_tick-19,true},{floor_tick-20,false}});
    run({{floor_tick-20,false},{floor_tick-19,true}});
    // The old edge's age BEFORE the new one is 40 vs 39.
    run({{release,true,release-41},{release,false,release-40}});
    run({{release,false,release-40},{release,true,release-41}});
    // No tech without a floor callback. Main-stick ASDI if C is unavailable.
    run({{release,false,-1,false},{release,false,-1,false,false}});
    run({{release,true},{-1,false}});
    run({{release,true},{-1,false}},true);
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Vanilla;
    RuntimeAdapter stock;
    CHECK(stock.start(d));
    for (int n = 0; n <= floor_tick; ++n) {
        const auto s = sample(n,{{release,true},{release,true}});
        Effects out{};
        CHECK(stock.tick(n,s.pads,s.events,out));
        for (const auto& f : out)
            CHECK(!f.impact && !f.launch && !f.defense.contact && !f.hitstun_ticks && f.shift == crouch::Stick{});
    }
    std::printf("PASS %d combined Amsah adapter checks, synthetic_contact=1 gameplay_accepted=0\n", checks);
}
