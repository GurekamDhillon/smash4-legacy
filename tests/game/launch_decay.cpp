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

int main() {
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
    std::puts("PASS neutral airborne launch decay, profile isolation, restore and replay");
}
