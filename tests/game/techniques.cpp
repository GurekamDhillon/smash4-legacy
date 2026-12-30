// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/techniques.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>

using namespace gameplay;
static_assert(std::is_trivially_copyable_v<DashTurn> && std::is_trivially_copyable_v<SpecialTurn>);
static_assert(std::is_trivially_copyable_v<Dacus> && std::is_trivially_copyable_v<AirDodgeSlide>);

static int checks;
static void require(bool ok, const char* test, int line) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "Technique check failed on line %d: %s\n", line, test);
        std::exit(1);
    }
}
#define CHECK(...) require((__VA_ARGS__), #__VA_ARGS__, __LINE__)

static bool near(float a, float b) { return std::abs(a-b) < 1e-5f; }

static void turns() {
    DashTurn dash;
    auto reverse = [&] {
        CHECK(dash.update(true, true, false, false, true) == Turn::ReverseDash);
    };
    reverse();
    const auto checkpoint = dash;
    CHECK(dash.update(false, false, true, false, true) == Turn::PivotSlide);
    CHECK(dash.update(false, false, true, false, true) == Turn::None);
    dash = checkpoint;
    CHECK(dash.update(false, false, false, true, true) == Turn::ReverseJump);
    CHECK(dash.update(false, false, false, true, true) == Turn::None);
    reverse();
    CHECK(dash.update(false, false, true, true, false) == Turn::None);
    CHECK(dash.update(false, false, true, true, true) == Turn::None);
    reverse();
    CHECK(dash.update(true, true, true, false, true) == Turn::ReverseDash);
    CHECK(dash.update(false, false, true, false, true) == Turn::PivotSlide);
    reverse();
    CHECK(dash.update(false, true, true, true, true) == Turn::None);
    CHECK(!dash.pending);
    CHECK(dash.update(true, true, false, true, false) == Turn::ReverseJump);
    CHECK(!dash.pending);
    CHECK(dash.update(true, true, false, false, false) == Turn::ReverseDash);
    CHECK(dash.update(false, false, true, false, true) == Turn::None);
    reverse();
    CHECK(dash.update(false, false, true, true, true) == Turn::ReverseJump);
    for (int delay : {2, 3, 15, 120}) {
        for (bool jump : {false, true}) {
            reverse();
            for (int tick = 1; tick < delay; ++tick) {
                CHECK(dash.update(false, false, false, false, true) == Turn::None);
                CHECK(!dash.pending);
            }
            CHECK(dash.update(false, false, !jump, jump, true) == Turn::None);
        }
    }
}

static void specials() {
    using Phase = SpecialPhase;
    for (int sign : {-1, 1}) {
        for (bool bounce : {false, true}) {
            int face = sign;
            float vx = 2.5f * sign;
            SpecialTurn turn;
            const int after = bounce ? sign : -sign;
            auto sample = [&](Phase phase, int side, bool allowed = true) {
                return turn.sample(phase, side < 0, side > 0, allowed, face, vx);
            };
            CHECK(!sample(Phase::Before, bounce ? -sign : 0));
            CHECK(!sample(Phase::Start, 0));
            const auto saved = turn;
            CHECK(!sample(Phase::After, -after));
            CHECK(sample(Phase::After, after));
            CHECK(face == after && vx == -2.5f * sign);
            CHECK(!sample(Phase::After, after));
            CHECK(!sample(Phase::After, 0) && !sample(Phase::After, after));
            turn = saved;
            face = sign;
            vx = sign * 2.5f;
            CHECK(sample(Phase::After, after));
            CHECK(face == after && vx == -2.5f * sign);
            turn = saved;
            CHECK(!sample(Phase::Outside, 0));
            CHECK(!sample(Phase::After, after));
            turn = saved;
            CHECK(!turn.sample(Phase::After, true, true, true, face, vx));
            CHECK(!sample(Phase::After, after) && !turn.open);
            turn = saved;
            CHECK(!sample(Phase::After, after, false) && !turn.open);
            CHECK(!sample(Phase::After, 0) && !sample(Phase::After, after));
        }
        int face = sign;
        float vx = 1.f;
        SpecialTurn turn;
        auto back = [&](Phase p) { return turn.sample(p, sign == 1, sign == -1, true, face, vx); };
        CHECK(!back(Phase::Outside) && !back(Phase::Before) && !back(Phase::Start));
        CHECK(!back(Phase::After) && !turn.before);
        CHECK(!turn.sample(Phase::After, false, false, true, face, vx));
        CHECK(back(Phase::After));
        CHECK(!turn.sample(Phase::Start, false, false, false, face, vx));
        CHECK(!back(Phase::After) && !turn.open);
        turn.start(0, false, true);
        CHECK(!turn.finish(true, true, face, vx));
    }
    Controls controls;
    controls.turn[0].update(true, true, false, false, true);
    controls.special[0].start(-1, true, true);
    controls.special[1].start(1, false, true);
    CHECK(controls.reset(0));
    CHECK(!controls.turn[0].pending && !controls.special[0].open && controls.special[1].open);
}

static void dacus() {
    for (unsigned age = 0; age != 5; ++age) {
        for (unsigned bits = 0; bits != 32; ++bits) {
            Dacus test;
            DacusFrame frame{age, bool(bits & 1), bool(bits & 2), bool(bits & 4),
                             bool(bits & 8), bool(bits & 16)};
            CHECK(test.update(frame) == (bits == 15 && age < 2));
            CHECK(!test.update(frame));
        }
    }
    Dacus state;
    CHECK(!state.update({0, false, true, true, true}));
    CHECK(!state.update({0, true, true, true, true}));
    CHECK(!state.update({0, true, true, true, false}));
    auto saved = state;
    CHECK(state.update({1, true, true, true, true}));
    CHECK(!state.update({1, true, true, true, false}));
    CHECK(!state.update({1, true, true, true, true}));
    CHECK(!state.update({}));
    CHECK(state.update({0, true, true, true, true}));
    CHECK(!saved.update({1, true, true, true, true, true}));
    CHECK(!saved.update({1, true, true, true, true}));
}

static void slides() {
    using From = DodgeOrigin;
    using Touch = DodgeContact;
    using Land = DodgeLanding;
    Rules rules{};
    rules.air_dodge_speed = 3.1f;
    rules.air_dodge_decay = .9f;
    rules.air_dodge_landing_lag = 10.f;
    AirDodgeSlide state;
    CHECK(!state.begin(rules, From::Ground, true, true, .8f, -.6f));
    CHECK(!state.begin(rules, From::Airborne, false, true, .8f, -.6f));
    CHECK(!state.begin(rules, From::Airborne, true, false, .8f, -.6f));
    CHECK(!state.begin(rules, From::Airborne, true, true, 2.f, -.6f));
    CHECK(!state.begin(rules, From::Airborne, true, true, 0, std::numeric_limits<float>::quiet_NaN()));
    CHECK(state.contact(rules, Touch::LandFloor).kind == Land::None);
    for (auto from : {From::JumpTakeoff, From::Airborne}) {
        for (float sign : {-1.f, 1.f}) {
            CHECK(state.begin(rules, from, true, true, sign * .8f, -.6f));
            CHECK(!state.begin(rules, from, true, true, -sign, 0));
            CHECK(near(state.x(), sign * 2.48f) && near(state.y(), -1.86f));
            state.decay(rules);
            CHECK(near(state.x(), sign * 2.232f) && near(state.y(), -1.674f));
            const auto saved = state;
            for (auto blocked : {Touch::None, Touch::Wall, Touch::Ceiling, Touch::PassedPlatform}) {
                CHECK(state.contact(rules, blocked).kind == Land::None && state.active());
            }
            for (auto floor : {Touch::LandFloor, Touch::LandPlatform}) {
                state = saved;
                const auto result = state.contact(rules, floor);
                CHECK(result.kind == (from == From::JumpTakeoff ? Land::Wavedash : Land::Waveland));
                CHECK(result.ground_speed == saved.x() && result.lag == 10.f);
                CHECK(!state.active() && state.x() == 0.f && state.y() == 0.f);
                CHECK(state.contact(rules, floor).kind == Land::None);
            }
            state = saved;
            state.interrupt();
            CHECK(state.contact(rules, Touch::LandFloor).kind == Land::None);
        }
    }
    CHECK(state.begin(rules, From::Airborne, true, true, .24f, -.24f));
    CHECK(state.x() == 0.f && state.y() == 0.f);
    CHECK(state.contact(rules, Touch::LandFloor).kind == Land::Special);
    // An exact axis must stay exact, including a signed zero from a
    // mirrored local stick or a neutral axis decoded from the wire.
    for (float zero : {0.f,-0.f}) for (float sign : {-1.f,1.f}) {
        CHECK(state.begin(rules, From::Airborne, true, true, zero, sign*.25f));
        CHECK(state.x() == 0.f && !std::signbit(state.x()));
        CHECK(state.y() == sign*rules.air_dodge_speed);
        state.decay(rules);
        const auto vertical = state.contact(rules, Touch::LandFloor);
        CHECK(vertical.kind == Land::Special && vertical.ground_speed == 0.f);
        CHECK(state.begin(rules, From::JumpTakeoff, true, true, sign, zero));
        CHECK(state.y() == 0.f && !std::signbit(state.y()));
        CHECK(state.x() == sign*rules.air_dodge_speed);
        CHECK(state.contact(rules, Touch::LandPlatform).kind == Land::Wavedash);
        // Nothing outside an exact cardinal may snap to the axis.
        CHECK(state.begin(rules, From::Airborne, true, true, sign*.001f, -1.f));
        CHECK(state.x()*sign > 0.f && state.y() < 0.f);
        CHECK(state.contact(rules, Touch::LandFloor).kind == Land::Waveland);
    }
    CHECK(state.begin(rules, From::Airborne, true, true, .25f, 0));
    CHECK(near(state.x(), 3.1f));
    state.replace_velocity(-1.125f, -.6f);
    CHECK(state.contact(rules, Touch::LandPlatform).ground_speed == -1.125f);
}

int main() {
    turns();
    specials();
    dacus();
    slides();
    std::printf("PASS %d synthetic turn, special, DACUS and air-dodge checks\n", checks);
}
