// SPDX-License-Identifier: GPL-3.0-or-later
// No window, devices, game image or content files are needed.
#include "../../game/l_cancel.h"
#include "../../host/driver_pad.h"
#include "../../host/gc_report.h"
#include <cstdio>
#include <cstdlib>
#include <type_traits>

using namespace gameplay;
static_assert(std::is_trivially_copyable_v<LCancel>);

static int checks;
static void require(bool ok, const char* expression, int line) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "line %d failed %s\n", line, expression);
        std::exit(1);
    }
}
#define CHECK(expr) require((expr), #expr, __LINE__)

static constexpr os::Pad gc(uint32_t buttons = 0) {
    return {os::PadKind::GameCube, buttons};
}
static Parameters fighter() {
    Parameters p{};
    p.landingairn_lag = 19;
    p.landingairf_lag = 20;
    p.landingairb_lag = 23;
    p.landingairhi_lag = 1;
    p.landingairlw_lag = 31;
    return p;
}
static LCancel manual() {
    LCancel state;
    state.configure(true);
    return state;
}

static void lag_and_edges() {
    const Parameters p = fighter();
    const float full[] = {19, 20, 23, 1, 31}, shortened[] = {9, 10, 11, 1, 15};
    for (int i = 0; i < 5; ++i) {
        const auto side = Aerial(i);
        LCancel automatic;
        CHECK(!automatic.manual());
        CHECK(landing(p,side) == full[i] / 2);
        CHECK(automatic.land(p,side) == shortened[i]);
        CHECK(automatic.flash() == LCancelFlash{});
        for (auto button : {os::PAD_L, os::PAD_R, os::PAD_ZR}) {
            for (int age = 0; age <= 8; ++age) {
                auto state = manual();
                state.push(gc(button));
                for (int j = 0; j < age; ++j) state.push(gc());
                CHECK(state.flash().amount == 0);
                CHECK(state.land(p,side) == (age < 7 ? shortened[i] : full[i]));
                CHECK(state.flash().amount == .85f);
                CHECK(state.flash().g == (age < 7 ? 1.f : .06f));
            }
        }
    }

    // Simultaneous or alternating shoulders share a single held bit.
    auto state = manual();
    for (int i = 0; i < 512; ++i) state.push(gc(i % 2 ? os::PAD_L : os::PAD_R));
    state.push(gc(os::PAD_L | os::PAD_ZR));
    CHECK(state.land(p,Aerial::Neutral) == 19);
    state.push(gc());
    state.push(gc(os::PAD_ZR));
    CHECK(state.land(p,Aerial::Neutral) == 9);
    state.push({});
    CHECK(state.land(p,Aerial::Neutral) == 19);
    state.reset();
    CHECK(state.manual() && state.flash().amount == 0);
    state.push(gc(os::PAD_ZL | os::PAD_A));
    CHECK(state.land(p,Aerial::Neutral) == 19);
    for (auto kind : {os::PadKind::GamePad, os::PadKind::Pro}) {
        for (auto button : {os::PAD_L, os::PAD_R, os::PAD_ZL, os::PAD_ZR}) {
            state.reset();
            state.push({kind, button});
            CHECK(state.land(p,Aerial::Neutral) == 9);
        }
    }

    state.reset();
    state.push(gc(os::PAD_L));
    state.configure(false);
    CHECK(!state.manual() && state.land(p,Aerial::Back) == 11);
    CHECK(state.flash().amount == 0);
    state.configure(true);
    state.push(gc(os::PAD_L));
    CHECK(state.land(p,Aerial::Back) == 23);
    state.push(gc());
    state.push(gc(os::PAD_R));
    state.configure(true);
    CHECK(state.land(p,Aerial::Back) == 11);
    state.configure(false);
    CHECK(state.flash().amount == 0);

    // Fighter_procInput_Inner1 retains pressed bits only during hitlag.
    state = manual();
    state.push(gc(os::PAD_R), true);
    for (int i = 0; i < 12; ++i) state.push(gc(), true);
    for (int i = 0; i < 6; ++i) state.push(gc());
    CHECK(state.land(p,Aerial::Neutral) == 9);
    state.push(gc());
    CHECK(state.land(p,Aerial::Neutral) == 19);
    state.reset();
    state.push(gc(os::PAD_R));
    state.push(gc());
    for (int i = 0; i < 7; ++i) state.push(gc(), true);
    CHECK(state.land(p,Aerial::Neutral) == 19);
}

static void analog() {
    const auto p = fighter();
    auto state = manual();
    auto pad = gc();
    pad.left_trigger = .30f;
    state.push(pad);
    CHECK(state.land(p,Aerial::Forward) == 20);
    pad.left_trigger = std::nextafter(.30f, 1.f);
    state.push(pad);
    CHECK(state.land(p,Aerial::Forward) == 10);
    for (int i = 0; i < 7; ++i) state.push(pad);
    state.push(gc(os::PAD_R));
    CHECK(state.land(p,Aerial::Forward) == 20);
    pad.left_trigger = .30f;
    state.push(pad);
    pad.right_trigger = .31f;
    state.push(pad);
    CHECK(state.land(p,Aerial::Forward) == 10);

    // Real report decoder with synthetic bytes, then the same quantized wire
    // representation used remotely. The reference calibration maps 75 to .30.
    const host::AdapterCalibration cal{{128,128,128,128,30,30}, {127,127,127,127},
                                       {127,127,127,127,150,150}};
    std::array<uint8_t,37> bytes{0x21,0x10,0,0,128,128,128,128,0,0};
    for (int side = 0; side < 2; ++side) {
        for (int value = 0; value < 256; ++value) {
            bytes[8] = bytes[9] = 0;
            bytes[8 + side] = uint8_t(value);
            CHECK(host::decode_adapter(bytes.data(),bytes.size(),0,cal,pad) == host::AdapterStatus::Connected);
            host::pad_wire::Bytes wire{};
            os::Pad remote{};
            CHECK(host::pad_wire::pack(pad,wire));
            CHECK(host::pad_wire::unpack(wire,remote));
            const float expected = value > 75 ? 10 : 20;
            for (const auto& sample : {pad,remote}) {
                state.reset();
                state.push(sample);
                CHECK(state.land(p,Aerial::Forward) == expected);
            }
        }
    }
    bytes[8] = bytes[9] = 0;
    bytes[3] = 2; // GameCube Z
    CHECK(host::decode_adapter(bytes.data(),bytes.size(),0,cal,pad) == host::AdapterStatus::Connected);
    CHECK(pad.buttons == os::PAD_ZR);
    state.reset();
    state.push(pad);
    CHECK(state.land(p,Aerial::Forward) == 10);
}

static void feedback_and_rollback() {
    const auto p = fighter();
    auto other = p;
    other.landingairn_lag = 36;
    const float factor[] = {1,1,1,1,1,1,1,.75f,.5f,.25f,0,0};
    auto left = manual(), right = manual();
    left.push(gc(os::PAD_L));
    right.push(gc());
    const auto snapshot = left;
    CHECK(left.land(p,Aerial::Neutral) == 9);
    CHECK(right.land(other,Aerial::Neutral) == 36);
    for (const float scale : factor) {
        const auto before = left;
        const float amount = .85f * scale;
        const LCancelFlash green{.12f,1.f,.12f,amount}, red{1.f,.06f,.05f,amount};
        CHECK(left.flash() == (scale ? green : LCancelFlash{}));
        CHECK(right.flash() == (scale ? red : LCancelFlash{}));
        CHECK(left.flash().amount == amount && left == before);
        left.push(gc());
        right.push(gc());
    }
    // Discard a predicted failure, restore the pre-landing edge, replay
    // the correction and restore again during the fade.
    CHECK(left.land(p,Aerial::Neutral) == 19 && left.flash().r == 1);
    left = snapshot;
    CHECK(left.land(p,Aerial::Neutral) == 9 && left.flash().g == 1);
    for (int i = 0; i < 7; ++i) left.push(gc());
    const auto faded = left;
    for (int i = 0; i < 3; ++i) left.push(gc());
    CHECK(left.flash().amount == 0);
    left = faded;
    CHECK(left.flash().amount == .85f * .75f);
    CHECK(right.flash().amount == 0);
}

#ifdef S4_COMPARE_MU_LCANCEL
// Optional differential check. Link the user's unmodified MU renderer helper
// with a synthetic fighter readout and a tint sink. No game or GPU is opened.
#include "lcancel.h"
#include "mu_lcancel_flash.h"
static MuLcancelView view{};
static LCancelFlash observed{};
static uint32_t tick;
namespace host {
uint32_t retrace_count() { return tick; }
uint32_t rd32(uint32_t) { std::abort(); }
uint8_t rd8(uint32_t) { std::abort(); }
void log(const char*, ...) {}
}
namespace slippi::online {
int session_mode() { return -1; }
int local_player_index() { return 0; }
bool in_online_menus() { return false; }
}
namespace gx {
void set_owner_tracking(bool) {}
void clear_player_tints() { observed = {}; }
void set_player_tint(int slot,float r,float g,float b,float amount) {
    if (slot == 0) observed = {r,g,b,amount};
}
}
static void compare_reference() {
    host::PadState pads[4]{};
    lcancel::set_native_view([](MuLcancelView* out) { *out = view; });
    lcancel::set_flash_mode(MU_LCFLASH_MU_BOTH);
    view.have_common = 1;
    view.lcancel_window = 7;
    auto& fighter_view = view.port[0];
    fighter_view.present = 1;
    for (int side = 0; side < 5; ++side) {
        for (int age : {0,6,7,8,255}) {
            auto state = manual();
            state.push(gc(os::PAD_R));
            for (int i = 0; i < age; ++i) state.push(gc());
            fighter_view.motion_id = 65 + side;
            fighter_view.ground_or_air = 1;
            ++tick;
            lcancel::apply(pads);
            fighter_view.motion_id = 70 + side;
            fighter_view.ground_or_air = 0;
            fighter_view.frames_since_trigger = age;
            state.land(fighter(),Aerial(side));
            for (int i = 0; i < 12; ++i) {
                ++tick;
                lcancel::apply(pads);
                CHECK(state.flash() == observed);
                state.push(gc());
            }
        }
    }
    std::puts("PASS 300 per-frame RGBA comparisons with the Melee Unlocked renderer helper");
}
#endif

int main() {
    lag_and_edges();
    analog();
    feedback_and_rollback();
#ifdef S4_COMPARE_MU_LCANCEL
    compare_reference();
#endif
    std::printf("PASS %d L-cancel checks\n",checks);
}
