// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic resolver inputs only. There is no grab detector, throw formula,
// victim percent, tumble threshold or guest callback under test here.
#include "../../game/runtime_adapter.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>

using namespace gameplay;
namespace {
int checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr, "failure %d\n", __LINE__); std::exit(1); } } while (0)

enum class Route { Steer, Straight, Interrupt };
using Routes = std::array<Route, 2>;
struct Observation {
    crouch::Stick shift;
    std::optional<influence::Velocity> launch;
    int stun;
    bool operator==(const Observation&) const = default;
};
using Trace = std::array<std::array<Observation, 2>, 7>;

MatchSetup setup() {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.1f;
    cfg.rules.hitstun_per_knockback = .4f;
    for (auto& p : cfg.players) p.flick = .7f;
    return cfg;
}

// One-based wire ticks. A crouched hit is interrupted before release.
// Repeat the hit from Other with down still held, then vary only the
// resolver decision and supplied velocity, independently of the input.
Events events(int n, Routes routes, float speed) {
    Events actors{};
    for (int i = 0; i < 2; ++i) {
        auto& e = actors[i];
        e.present = true;
        e.facing = i ? -1 : 1;
        if (n == 1 || n == 4) {
            e.damage = DamageTick::Impact;
            e.pre_hit = n == 1 ? crouch::Pose::SquatWait : crouch::Pose::Other;
            e.base_knockback = 120;
            e.resolved_knockback = n == 1 ? 80.f : 120.f;
            e.damage_points = 3;
            e.hitlag = true;
        } else if (n == 2 || (n == 5 && routes[i] == Route::Interrupt)) {
            e.damage = DamageTick::Interrupt;
        } else if (n >= 5 && n <= 7 && routes[i] != Route::Interrupt) {
            e.damage = DamageTick::Frozen;
            e.hitlag = e.can_sdi = true;
        } else if (n == 3 || n == 8 || n == 9) {
            // Stale and repeated callbacks deliberately include valid sticks
            // and a velocity. Neither may produce a second launch.
            e.damage = DamageTick::Release;
            e.velocity = {speed * e.facing, 0};
            e.can_steer = routes[i] != Route::Straight;
            e.secondary_available = true;
        }
    }
    return actors;
}

void verify(const Observation& o, int n, int seat, Route route, float speed) {
    const bool interrupted = route == Route::Interrupt && n >= 5;
    int stun = 0;
    if (n == 1) stun = 32;
    if (n >= 4 && !interrupted) stun = n == 10 ? 47 : 48;
    CHECK(o.stun == stun);
    if (n != 8 || interrupted) {
        CHECK(!o.launch && o.shift == crouch::Stick{});
        return;
    }
    // Disabling trajectory steering leaves C-stick ASDI intact.
    const float sign = seat ? -1.f : 1.f;
    CHECK(o.launch && o.shift == crouch::Stick{3.f * sign, 0});
    if (route == Route::Straight) {
        CHECK(*o.launch == influence::Velocity{speed * sign, 0});
        return;
    }
    const double angle = (seat ? 4.5 : 18.) * std::numbers::pi / 180.;
    CHECK(std::abs(o.launch->x - speed * sign * std::cos(angle)) < 1.e-5);
    CHECK(std::abs(o.launch->y + speed * std::sin(angle)) < 1.e-5);
    CHECK(std::abs(std::hypot(o.launch->x, o.launch->y) - speed) < 1.e-5);
}

void exercise(Routes actual, Routes predicted, float speed) {
    RuntimeAdapter adapter;
    CHECK(adapter.start({}, setup()));
    driver::Pads pads{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
    pads.player[0].left_y = -1;
    pads.player[1].left_y = -.5f;
    pads.player[0].right_x = 1;
    pads.player[1].right_x = -1;
    Controls controls{};
    auto tick = [&](int n, Routes routes) {
        const auto actors = events(n, routes, speed);
        controls.push(pads, {actors[0].hitlag, actors[1].hitlag});
        Effects out{};
        CHECK(adapter.corrected(n, controls, actors, out));
        std::array<Observation, 2> observed{};
        for (int i = 0; i < 2; ++i) {
            const auto& f = out[i];
            if (n == 1 || n == 4) {
                CHECK(f.impact && f.impact->knockback == (n == 1 ? 80 : 120));
                CHECK(f.impact->hitlag == (n == 1 ? 2 : 4));
            } else CHECK(!f.impact);
            observed[i] = {f.shift, f.launch, f.hitstun_ticks};
            verify(observed[i], n, i, routes[i], speed);
        }
        return observed;
    };
    for (int n = 1; n <= 3; ++n) tick(n, actual);
    const auto saved = controls;
    auto replay = [&](Routes routes) {
        controls = saved;
        Trace trace{};
        for (int n = 4; n <= 10; ++n) trace[n - 4] = tick(n, routes);
        CHECK(adapter.frame() == 10);
        return trace;
    };
    const auto reference = replay(actual);
    const auto wrong = replay(predicted);
    for (int i = 0; i < 2; ++i) {
        if (actual[i] != predicted[i]) CHECK(wrong[4][i] != reference[4][i]);
        else for (size_t t = 0; t < reference.size(); ++t) CHECK(wrong[t][i] == reference[t][i]);
    }
    CHECK(replay(actual) == reference);
}
} // namespace

int main() {
    using enum Route;
    for (float speed : {.75f, 4.f}) {
        exercise({Steer, Straight}, {Interrupt, Straight}, speed);
        exercise({Straight, Interrupt}, {Straight, Steer}, speed);
        exercise({Interrupt, Steer}, {Straight, Steer}, speed);
    }
    std::printf("PASS %d synthetic release checks, gameplay_accepted=0\n", checks);
}
