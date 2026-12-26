// SPDX-License-Identifier: GPL-3.0-or-later
// Isolated normal-hit rules with synthetic inputs. No device or game content.
#include "../../game/crouch.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>

using namespace gameplay::crouch;
static_assert(std::is_trivially_copyable_v<DamageShift>);

static int checks;
static void require(bool ok, const char* test, int line) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "Crouch check failed on line %d: %s\n", line, test);
        std::exit(1);
    }
}
#define CHECK(...) require((__VA_ARGS__), #__VA_ARGS__, __LINE__)

constexpr Stick down{0,-1}, up{0,1}, right{1,0}, neutral{};

static void impact() {
    const Pose poses[] = {Pose::Other, Pose::Squat, Pose::SquatWait, Pose::SquatRv};
    for (int i = 0; i < 4; ++i) {
        const auto pose = poses[i];
        const bool reduced = i == 1 || i == 2;
        CHECK(eligible(pose) == reduced);
        CHECK(knockback(pose, 0.f) == 0.f);
        CHECK(knockback(pose, 90.f) == (reduced ? 60.f : 90.f));
        CHECK(victim_hitlag(pose, 0) == 0.f);
        CHECK(victim_hitlag(pose, 5, 1.5f) == (reduced ? 4.f : 6.f));
        CHECK(victim_hitlag(pose, 6, 1.5f) == (reduced ? 4.f : 7.f));
        CHECK(victim_hitlag(pose, 6, 0.f) == 0.f);
        CHECK(victim_hitlag(pose, 6, 0.f, 5.f) == 5.f);
        CHECK(victim_hitlag(pose, 6, 1.f, 6.5f) == 6.5f);
        CHECK(victim_hitlag(pose, 90) == 20.f);
        CHECK(victim_hitlag(pose, 6, 1.f, 25.f) == 20.f);
        for (int damage = 1; damage <= 300; ++damage) {
            for (int halves = 1; halves <= 4; ++halves) {
                int frames = ((damage / 3 + 3) * halves) / 2;
                if (reduced) frames = (2 * frames) / 3;
                if (frames > 20) frames = 20;
                CHECK(victim_hitlag(pose, damage, .5f * halves) == frames);
            }
        }
    }
    CHECK(victim_hitlag(Pose::Squat, 6, -1.f) == 0.f);
    CHECK(victim_hitlag(Pose::Other, 6, std::numeric_limits<float>::infinity()) == 0.f);
}

static void held_direction() {
    DamageShift state;
    CHECK(state.during(down) == neutral);
    CHECK(state.exit(down, right) == neutral);
    state.begin(down);
    // A held down input does not pulse again, including on timer saturation.
    for (int i = 0; i < 600; ++i) CHECK(state.during(down) == neutral);
    CHECK(state.exit(down, neutral) == Stick{0,-3});
    CHECK(state.exit(down, neutral) == neutral);
    CHECK(state.during(up) == neutral);
    CHECK(knockback(Pose::Other, 90.f) == 90.f);
    state.begin(down);
    CHECK(state.during(neutral) == neutral);
    CHECK(state.during(down) == Stick{0,-6});
    CHECK(state.during(down) == neutral);
    CHECK(state.during(up) == Stick{0,6});
    CHECK(state.during(down) == Stick{0,-6});
    CHECK(state.exit(neutral, neutral) == neutral);
}

static void timing_and_thresholds() {
    DamageShift state;
    for (int age = 0; age <= 6; ++age) {
        state.begin(neutral);
        for (int n = 0; n < age; ++n) CHECK(state.during({.4f,0}) == neutral);
        CHECK(state.during(right) == (age < 4 ? Stick{6,0} : neutral));
        CHECK(state.during(right) == neutral);
    }
    const float edge = .7f, below = std::nextafter(edge, 0.f);
    CHECK(filtered({.28f,-.28f}) == neutral);
    CHECK(filtered({std::nextafter(.28f,1.f),0}).x > 0.f);
    state.begin(neutral);
    CHECK(state.during({below,.28f}) == neutral);
    CHECK(state.during({edge,0}) == Stick{6.f*edge,0});
    // A new axis is enough. Consuming both axes prevents repeat movement.
    CHECK(state.during({.5f,-.5f}) == Stick{3,-3});
    CHECK(state.during({.5f,-.5f}) == neutral);
    CHECK(state.during({.5f,.5f}) == Stick{3,3});
    state.begin(neutral);
    CHECK(state.during(down, false) == neutral);
    CHECK(state.during(down, true) == Stick{0,-6});
    state.begin(neutral);
    for (int i = 0; i < 4; ++i) CHECK(state.during(down, false) == neutral);
    CHECK(state.during(down, true) == neutral);
    CHECK(state.exit(down, neutral) == Stick{0,-3});
}

static void exit_priority_and_rollback() {
    DamageShift state;
    state.begin(neutral);
    CHECK(state.exit(down, right) == Stick{3,0});
    state.begin(neutral);
    CHECK(state.exit(down, {.69f,.25f}) == Stick{0,-3});
    state.begin(neutral);
    CHECK(state.exit(up, {0,-.7f}) == Stick{0,-.7f*3.f});
    state.begin(neutral);
    CHECK(state.exit({.5f,.5f}, neutral) == Stick{1.5f,1.5f});
    state.begin(neutral);
    CHECK(state.exit({.49f,.49f}, neutral) == neutral);

    state.begin(neutral);
    CHECK(state.during({0,-.5f}) == neutral);
    const auto before = state;
    const auto first = state.during(down);
    const auto second = state.during(down);
    const auto last = state.exit(down, neutral);
    CHECK(first == Stick{0,-6} && second == neutral && last == Stick{0,-3});
    auto replay = before;
    CHECK(replay.during(down) == first);
    CHECK(replay.during(down) == second);
    CHECK(replay.exit(down, neutral) == last);
    CHECK(replay.exit(down, neutral) == neutral);
    auto corrected = before;
    CHECK(corrected.during(up) == Stick{0,6});
    CHECK(corrected.exit(neutral, right) == Stick{3,0});
    CHECK(state.exit(up, neutral) == neutral);
}

int main() {
    impact();
    held_direction();
    timing_and_thresholds();
    exit_priority_and_rollback();
    std::printf("PASS %d synthetic crouch, victim hitlag, SDI and ASDI checks\n", checks);
}
