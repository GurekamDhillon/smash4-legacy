// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/launch_decay.h"
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <limits>

using gameplay::AirLaunch;
using gameplay::influence::Velocity;
using Axis = AirLaunch::Axis;
using Profile = mu_net::GameplayProfile;
constexpr gameplay::Rules rules{.03f, .4f, .051f, 0.f, 0.f, 0.f, 0.f};
constexpr auto legacy = Profile::Legacy;
#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

static bool same(Velocity a, Velocity b) {
    const auto bits = [](float v) { return std::bit_cast<std::uint32_t>(v); };
    return bits(a.x) == bits(b.x) && bits(a.y) == bits(b.y);
}

static void directional() {
    constexpr float inf = std::numeric_limits<float>::infinity();
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    auto launch = [](float kb, Velocity v) {
        return AirLaunch::from_release(legacy, rules, kb, Axis::Directional, v);
    };
    CHECK(!AirLaunch::start(legacy, rules, 100.f, Axis::Directional));
    CHECK(!AirLaunch::from_release(Profile::Vanilla, rules, 100, Axis::Directional, {2.4f,1.8f}));
    CHECK(!AirLaunch::from_release(legacy, rules, 100, Axis::Directional, {3,0}, Velocity{3,1}));
    CHECK(!launch(0, {1.e-20f,0}) && !launch(100, {}));
    CHECK(!launch(100, {nan,1}) && !launch(100, {2,-inf}));
    CHECK(!launch(100, {3,3}) && !launch(100, {3.0001f,0}));
    CHECK(!launch(20000000.f, {600000,0}));
    for (float kb : {-1.f, nan, inf}) CHECK(!launch(kb, {}));
    for (int x : {-1,1}) for (int y : {-1,1}) {
        auto state = launch(100, {x*2.4f, y*1.8f}).value();
        for (int i = 0; i <= 60; ++i) {
            const auto current = state.velocity();
            // Analytic 3:4:5 trajectory, independent of the polar update.
            const double speed = std::max(0., 3. - i*.051);
            CHECK(std::abs(current.x - x*.8*speed) < 1.e-5);
            CHECK(std::abs(current.y - y*.6*speed) < 1.e-5);
            if (!speed) CHECK(same(current, {}));
            state.tick(true);
            CHECK(same(current, state.velocity()));
            state.tick(false);
        }
    }
    for (float kb : {0.f, std::nextafter(1.7f,0.f), 1.7f, std::nextafter(1.7f,inf)}) {
        float speed = kb * rules.launch_speed_per_knockback;
        auto state = launch(kb, {0,speed}).value();
        state.tick(false);
        if (speed < .051f) CHECK(same(state.velocity(), {}));
        else {
            // Equality still subtracts the projected component. Some
            // libraries leave a small horizontal remainder at pi/2.
            CHECK(state.velocity().x == -.051f*std::cos(std::atan2(speed,0.f)));
            CHECK(state.velocity().y == speed-.051f);
        }
        state.tick(false);
        CHECK(same(state.velocity(), {}));
    }
}

int main() {
    directional();
    constexpr float inf = std::numeric_limits<float>::infinity();
    CHECK(!AirLaunch::start(Profile::Vanilla, rules, 100.f, Axis::Up));
    CHECK(!AirLaunch::start(static_cast<Profile>(2), rules, 100.f, Axis::Up));
    CHECK(!AirLaunch::start(legacy, rules, 100.f, static_cast<Axis>(9)));
    CHECK(!AirLaunch::start(legacy, rules, 100000000.f, Axis::Down));
    for (float kb : {-1.f, inf, -inf, std::numeric_limits<float>::quiet_NaN()})
        CHECK(!AirLaunch::start(legacy, rules, kb, Axis::Left));
    auto invalid = rules;
    invalid.launch_speed_decay = -.051f;
    CHECK(!AirLaunch::start(legacy, invalid, 100.f, Axis::Down));

    for (auto axis : {Axis::Left, Axis::Right, Axis::Up, Axis::Down}) {
        auto state = AirLaunch::start(legacy, rules, 100.f, axis).value();
        for (int frame = 0; frame <= 65; ++frame) {
            const auto v = state.velocity();
            const float along = axis == Axis::Left ? -v.x : axis == Axis::Right ?
                v.x : axis == Axis::Down ? -v.y : v.y;
            CHECK((axis == Axis::Left || axis == Axis::Right ? v.y : v.x) == 0.f);
            if (frame < 59) {
                CHECK(along > 0.f);
                CHECK(std::fabs(along - (3.f - .051f * frame)) < .00001f);
            } else CHECK(same(v, {}));
            state.tick(true);
            CHECK(same(v, state.velocity()));
            state.tick(false);
        }
    }

    // Binary32 products straddle the last decay step by one ULP.
    CHECK(1.7f * rules.launch_speed_per_knockback == rules.launch_speed_decay);
    for (float kb : {0.f, std::nextafter(1.7f, 0.f), 1.7f, std::nextafter(1.7f, inf)}) {
        auto state = AirLaunch::start(legacy, rules, kb, Axis::Left).value();
        state.tick(false);
        if (kb > 1.7f) CHECK(state.velocity().x < 0.f);
        else CHECK(same(state.velocity(), {}));
        state.tick(false);
        CHECK(same(state.velocity(), {}));
    }

    // Restore before a late freeze correction and replacement launch.
    const auto initial = AirLaunch::start(legacy, rules, 100.f, Axis::Left).value();
    auto predicted = initial;
    for (int i = 0; i < 8; ++i) predicted.tick(false);
    const auto checkpoint = predicted;
    for (int i = 8; i < 20; ++i) predicted.tick(false);
    auto direct = initial;
    auto replay = checkpoint;
    for (int i = 0; i < 60; ++i) {
        if (i == 22) direct = AirLaunch::start(legacy, rules, 40.f, Axis::Down).value();
        direct.tick(i == 10 || i == 11);
        if (i < 8) continue;
        if (i == 22) replay = AirLaunch::start(legacy, rules, 40.f, Axis::Down).value();
        replay.tick(i == 10 || i == 11);
        CHECK(same(direct.velocity(), replay.velocity()));
        if (i == 19) CHECK(!same(predicted.velocity(), replay.velocity()));
        if (i == 22) CHECK(replay.velocity().y < 0.f && replay.velocity().x == 0.f);
    }
    CHECK(same(replay.velocity(), {}));
    std::puts("PASS directional and neutral airborne launch decay, profile isolation, restore and replay");
}
