// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/runtime_adapter.h"
#include "../../game/landing_flash.h"
#ifdef S4_TEST_SCANBUF
#include "../../runtime/state/save.h"
#endif
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace gameplay;
namespace {
unsigned checks;
void check(bool ok, const char* what, int line) {
    ++checks;
    if (!ok) { std::fprintf(stderr,"line %d failed %s\n",line,what); std::exit(1); }
}
#define CHECK(expr) check((expr), #expr, __LINE__)
using Descriptor = mu_net::SessionDescriptor;
static constexpr int frames = 32;
MatchSetup setup() {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3.1f;
    cfg.rules.air_dodge_decay = .9f;
    cfg.rules.air_dodge_landing_lag = 10;
    for (int i = 0; i < 2; ++i) {
        auto& f = cfg.players[i];
        f.stats.landingairn_lag = i ? 23 : 19;
        f.flick = .7f;
        f.neutral = .2f;
        f.jump_buttons = os::PAD_X;
    }
    return cfg;
}
Descriptor legacy() {
    Descriptor d;
    d.manual_l_cancel = 1;
    d.action_buffer[0] = 2;
    d.cancel_switches = 1;
    return d;
}
Descriptor stock() {
    Descriptor d;
    d.profile = Profile::Vanilla;
    return d;
}
struct Trace {
    driver::Pads pads{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
    Events actors{};
    Trace() { actors[0].present = actors[1].present = true; }
};
Trace sample(int n, bool wrong = false) {
    Trace t;
    auto& p = t.pads.player[0];
    auto& q = t.pads.player[1];
    auto& a = t.actors[0];
    auto& b = t.actors[1];
    a.can_turn = a.can_pivot = n <= 1;
    if (n == 0) { p.left_x = -1; p.buttons = os::PAD_A; b.special = SpecialPhase::Start; }
    if (n == 1) { q.left_x = -1; b.special = SpecialPhase::After; b.reversible = true; }
    if (n == 0) b.reversible = true;
    if (n == 2) { a.eligible_press = os::PAD_A; a.cancel = Cancel::JumpGrab; }
    if (n == 3) {
        p.buttons = os::PAD_R; p.left_x = .8f; p.left_y = -.6f;
        a.dodge = DodgeTick::Begin; a.can_dodge = true;
        a.origin = DodgeOrigin::JumpTakeoff; a.contact = DodgeContact::PassedPlatform;
    }
    if (n == 4) { a.dodge = DodgeTick::Decay; a.contact = DodgeContact::LandPlatform; }
    if (n == 5) b.dash = {1,true,true,true,true,false};
    if (n == 6) { p.buttons = os::PAD_X; p.left_x = -1; a.can_turn = a.can_jump = true; }
    if (n == 7) p.left_trigger = .30f;
    if (n == 8 && !wrong) p.left_trigger = .31f;
    if (n == 14 || n == 26) a.landing = b.landing = Aerial::Neutral;
    if (n == 9) {
        b.damage = DamageTick::Impact; b.pre_hit = crouch::Pose::SquatWait;
        b.base_knockback = 120; b.damage_points = 15; b.hitlag = true;
    }
    if (n == 10 || n == 11) {
        b.damage = DamageTick::Frozen; b.can_sdi = true; b.hitlag = true;
        q.left_x = wrong ? -1.f : 1.f;
    }
    if (n == 12) {
        b.damage = DamageTick::Release; b.velocity = {2,0}; b.can_steer = b.secondary_available = true;
        q.left_y = 1; q.right_x = -1;
    }
    if (n == 16) {
        q.buttons = os::PAD_L; q.left_x = 1;
        b.dodge = DodgeTick::Begin; b.can_dodge = true;
        b.origin = DodgeOrigin::Airborne; b.contact = DodgeContact::LandFloor;
    }
    return t;
}

void check_effects(int n, const Effects& e) {
    const auto& a = e[0];
    const auto& b = e[1];
    CHECK(b.flash.amount == 0);
    if (n == 0) CHECK(a.turn == Turn::ReverseDash);
    if (n == 1) CHECK(a.turn == Turn::PivotSlide && b.reversed && b.facing == -1);
    if (n == 2) CHECK(a.press.buttons == os::PAD_A && a.press.age == 2 && a.press.at_press.left_x == -1);
    if (n == 3) CHECK(a.dodge_velocity && a.contact.kind == DodgeLanding::None);
    if (n == 4) CHECK(a.contact.kind == DodgeLanding::Wavedash && a.contact.lag == 10 &&
                       std::abs(a.contact.ground_speed - 3.1f * .8f * .9f) < 1.e-5f);
    if (n == 5) CHECK(b.dacus && !a.dacus);
    if (n == 6) CHECK(a.turn == Turn::ReverseJump);
    if (n == 9) CHECK(b.impact && b.impact->knockback == 80 && b.impact->hitlag == 5);
    if (n == 10) CHECK(b.shift.x == 6 && !b.launch);
    if (n == 11) CHECK(b.shift.x == 0);
    if (n == 12) CHECK(b.shift.x == -3 && b.launch && b.launch->x > 1.9f && b.launch->y > .61f);
    if (n == 14) CHECK(a.landing_lag == 9 && a.flash.g == 1 && a.flash.amount == .85f && b.landing_lag == 11);
    if (n == 16) CHECK(b.contact.kind == DodgeLanding::Waveland && b.contact.ground_speed == 3.1f);
    if (n == 21) CHECK(a.flash.amount == .85f * .75f);
    if (n == 24) CHECK(a.flash.amount == 0);
    if (n == 26) CHECK(a.landing_lag == 19 && a.flash.r == 1 && a.flash.amount == .85f);
}

void profiles() {
    RuntimeAdapter a;
    Effects effects{};
    CHECK(!a.tick(0, {}, {}, effects));
    auto bad = stock();
    bad.manual_l_cancel = 1;
    CHECK(!a.start(bad));
    bad = stock(); bad.cancel_switches = 1;
    CHECK(!a.start(bad));
    bad = stock(); bad.action_buffer[1] = 1;
    CHECK(!a.start(bad));
    bad = stock(); bad.profile = Profile(2);
    CHECK(!a.start(bad));
    CHECK(!a.start(legacy()));
    CHECK(a.start(stock()));
    for (int n = 0; n < frames; ++n) {
        auto s = sample(n);
        const auto before = std::bit_cast<std::array<std::byte,sizeof(driver::Pads)>>(s.pads);
        s.actors[0].facing = 0; // Stock must never inspect irrelevant Legacy events.
        CHECK(a.tick(n,s.pads,s.actors,effects));
        CHECK(std::memcmp(&s.pads,before.data(),before.size()) == 0);
        for (const auto& e : effects) {
            CHECK(!e.landing_lag && !e.dodge_velocity && !e.launch && !e.impact &&
                  !e.reversed && !e.dacus && !e.flash.amount && !e.press.buttons &&
                  e.turn == Turn::None && e.contact.kind == DodgeLanding::None && !e.shift.x);
        }
    }
    CHECK(!a.restore(15) && a.restore(16) && !a.restore(30));
    CHECK(a.start(legacy(),setup()) && !a.can_restore(16));
    CHECK(!a.tick(1, {}, {}, effects));
    auto s = sample(0);
    s.actors[1].speed = std::numeric_limits<float>::quiet_NaN();
    CHECK(!a.tick(0,s.pads,s.actors,effects) && a.frame() == 0);
    s = sample(0);
    CHECK(a.tick(0,s.pads,s.actors,effects));
    CHECK(!a.tick(0,s.pads,s.actors,effects));
    CHECK(a.restore(0));
    for (int n = 0; n < frames; ++n) {
        s = sample(n);
        CHECK(a.tick(n,s.pads,s.actors,effects));
        check_effects(n,effects);
    }
}

// Use the observed squat ticks as synthetic eligibility gates. This tests
// delivery and rewind, not whether the guest opens the gate on these ticks.
void paired_jump_windows() {
    enum class Route { Direct, Predicted, Corrected };
    auto cfg = setup();
    unsigned cases = 0, accepted = 0, immediate = 0;
    for (int first : {14,16})
    for (int w0 = 0; w0 <= 10; ++w0) for (int w1 = 0; w1 <= 10; ++w1)
    for (int a0 = 0; a0 <= 11; ++a0) for (int a1 = 0; a1 <= 11; ++a1) {
        const int age[] = {a0,a1}, ready[] = {first,first == 14 ? 16 : 14};
        Descriptor d{};
        d.profile = Profile::Legacy;
        d.action_buffer[0] = static_cast<uint8_t>(w0);
        d.action_buffer[1] = static_cast<uint8_t>(w1);
        RuntimeAdapter adapter;
        CHECK(adapter.start(d,cfg));
        Controls controls{}, before{};
        for (int i : {0,1}) CHECK(controls.buttons[i].configure(d.action_buffer[i]));
        auto step = [&](int t, Route route) {
            Trace input;
            Effects out{};
            for (int i : {0,1}) {
                if (t >= ready[i]) input.actors[i].eligible_press = os::PAD_X;
                if (t == ready[i]-age[i] && route != Route::Predicted) {
                    input.pads.player[i].buttons = os::PAD_X;
                    input.pads.player[i].left_x = i ? -.5f : .5f;
                }
            }
            if (route == Route::Direct) {
                CHECK(adapter.tick(t,input.pads,input.actors,out));
            } else {
                controls.push(input.pads);
                CHECK(adapter.corrected(t+1,controls,input.actors,out));
            }
            for (int i : {0,1}) {
                const auto& press = out[i].press;
                const bool take = route != Route::Predicted && t == ready[i] &&
                                  age[i] <= d.action_buffer[i];
                CHECK(press.buttons == (take ? uint32_t(os::PAD_X) : 0u));
                if (!take) continue;
                CHECK(press.age == unsigned(age[i]));
                CHECK(press.at_press.kind == input.pads.player[i].kind);
                CHECK(press.at_press.left_x == (i ? -.5f : .5f));
                if (route == Route::Corrected) {
                    ++accepted;
                    if (!age[i]) ++immediate;
                }
            }
        };
        for (int t = 0; t <= 17; ++t) step(t,Route::Direct);
        CHECK(adapter.start(d,cfg));
        // The earliest tap is at 14 - 11. Leave the gate open one
        // extra tick after the later action to catch double consumption.
        constexpr int rewind = 14 - 11;
        for (int t = 0; t <= 17; ++t) {
            if (t == rewind) before = controls;
            step(t,Route::Predicted);
        }
        controls = before;
        for (int t = rewind; t <= 17; ++t) step(t,Route::Corrected);
        CHECK(adapter.frame() == 18);
        ++cases;
    }
    CHECK(cases == 34848 && accepted == 34848 && immediate == 5808);
}

void corrections() {
    RuntimeAdapter a;
    CHECK(a.start(legacy(),setup()));
    Controls c;
    CHECK(c.buttons[0].configure(2));
    c.l_cancel[0].configure(true);
    c.switches.jump_grab = true;
    Controls saved;
    Effects effects;
    auto run = [&](int n, bool wrong) {
        auto s = sample(n,wrong);
        c.push(s.pads,{s.actors[0].hitlag,s.actors[1].hitlag});
        CHECK(a.corrected(n+1,c,s.actors,effects));
        if (!wrong) check_effects(n,effects);
    };
    for (int n = 0; n < 8; ++n) run(n,false);
    saved = c;
    for (int n = 8; n <= 14; ++n) run(n,true);
    CHECK(effects[0].landing_lag == 19 && effects[0].flash.r == 1);
    auto mismatched = saved;
    mismatched.l_cancel[0].configure(false);
    CHECK(!a.corrected(9,mismatched,{},effects) && a.frame() == 15);
    mismatched = saved;
    mismatched.switches.glide_toss = true;
    CHECK(!a.corrected(9,mismatched,{},effects) && a.frame() == 15);
    mismatched = saved;
    mismatched.buttons[1].configure(5);
    CHECK(!a.corrected(9,mismatched,{},effects) && a.frame() == 15);
    c = saved;
    for (int n = 8; n < frames; ++n) run(n,false);
    CHECK(!a.corrected(0,c,{},effects) && !a.corrected(2,c,{},effects));
}

// A malformed correction must not rewind the timeline, invalidate the current
// picture, or treat an unknown special phase as a valid follow-up flick.
void malformed_corrections() {
    for (int slot : {0,1}) {
        RuntimeAdapter a;
        CHECK(a.start(Descriptor{},setup()));
        Trace t;
        auto& e = t.actors[slot];
        e.reversible = true;
        e.special = SpecialPhase::Start;
        Effects effects;
        Controls pushed;
        pushed.push(t.pads);
        CHECK(a.corrected(1,pushed,t.actors,effects));
        t.pads.player[slot].left_x = -1;
        pushed.push(t.pads);
        const auto saved = pushed;
        e.special = SpecialPhase::After;
        CHECK(a.corrected(2,pushed,t.actors,effects) && effects[slot].reversed);
        const auto picture = a.picture();
        auto reject = [&](auto field, auto invalid) {
            auto malformed = t.actors;
            malformed[slot].*field = invalid;
            auto wire = saved;
            CHECK(!a.corrected(2,wire,malformed,effects));
            RuntimeAdapter::Tints colors;
            CHECK(!effects[slot].reversed && a.frame() == 2 && a.tints(picture,colors));
            CHECK(!a.tick(2,t.pads,malformed,effects) && a.frame() == 2);
        };
        reject(&FighterEvents::special,SpecialPhase(99));
        reject(&FighterEvents::dodge,DodgeTick(-1));
        reject(&FighterEvents::origin,DodgeOrigin(99));
        reject(&FighterEvents::contact,DodgeContact(-1));
        reject(&FighterEvents::damage,DamageTick(99));
        reject(&FighterEvents::pre_hit,crouch::Pose(99));
        reject(&FighterEvents::cancel,Cancel(-1));
        pushed = saved;
        CHECK(a.corrected(2,pushed,t.actors,effects) && effects[slot].reversed);
    }
}

void eligibility() {
    RuntimeAdapter a;
    Effects e;
    CHECK(a.start(legacy(),setup()));
    auto t = sample(3);
    t.actors[0].can_dodge = false;
    CHECK(a.tick(0,t.pads,t.actors,e) && !e[0].dodge_velocity);
    t.actors[0].can_dodge = true;
    CHECK(a.tick(1,t.pads,t.actors,e) && !e[0].dodge_velocity); // still held
    t = sample(4);
    CHECK(a.tick(2,t.pads,t.actors,e) && e[0].contact.kind == DodgeLanding::None);
    t = sample(12);
    CHECK(a.tick(3,t.pads,t.actors,e) && !e[1].launch && !e[1].shift.x);
    t = sample(0);
    t.actors[0].can_turn = false;
    t.actors[0].eligible_press = os::PAD_A;
    t.actors[0].cancel = Cancel::Taunt;
    CHECK(a.tick(4,t.pads,t.actors,e) && !e[0].press.buttons && e[0].turn == Turn::None);
    t = sample(2);
    t.actors[0].new_stock = true;
    CHECK(a.tick(5,t.pads,t.actors,e) && !e[0].press.buttons);
    t = sample(14);
    CHECK(a.tick(6,t.pads,t.actors,e) && e[0].landing_lag == 19);
    t.actors[0].present = false;
    CHECK(a.tick(7,t.pads,t.actors,e) && !e[0].flash.amount && !e[0].landing_lag);
    t = sample(3);
    t.pads.player[0].buttons = os::PAD_ZR;
    CHECK(a.tick(8,t.pads,t.actors,e) && !e[0].dodge_velocity);
    t = sample(14);
    CHECK(a.tick(9,t.pads,t.actors,e) && e[0].landing_lag == 9);
}

using Image = gfx::Scanout::Image;
const Image original{4,2,{0x648CB4FF,0x648CB4FF,0x648CB4FF,0x648CB400,
                          0x648CB489,0x648CB4FF,0x648CB4FF,0x648CB4FF}};
constexpr std::array<FighterPixel,8> owners{{
    {0,255},{1,255},{255,255},{0,255},{0,128},{1,0},{3,255},{1,128}
}};
void tint_pixels(const Image& source) {
    RuntimeAdapter a;
    auto d = legacy();
    d.manual_l_cancel = 3;
    CHECK(a.start(d,setup()));
    LandingFlash painter;
    Effects e;
    const uint32_t green[] = {0x22D836FF,0x33C556FF,0x43B275FF,0x549F95FF};
    const uint32_t red[] = {0xB02126FF,0x9D3C4AFF,0x8A566DFF,0x777191FF};
    RuntimeAdapter::Picture first{};
    CHECK(!painter.present(a,a.picture(),0,source,owners));
    for (int n=0;n<=10;++n) {
        auto t = n ? Trace{} : sample(14);
        if (!n) t.pads.player[0].buttons = os::PAD_L;
        CHECK(a.tick(n,t.pads,t.actors,e));
        const auto token = a.picture();
        if (!n) first = token;
        CHECK(!painter.present(a,token,n,source,owners)); // still speculative
        const Image* shown = painter.present(a,token,n+1,source,owners);
        CHECK(shown && shown->width == source.width && shown->height == source.height);
        if (n == 10) {
            CHECK(shown == &source);
            continue;
        }
        const int fade = n <= 6 ? 0 : n - 6;
        CHECK(shown->rgba[0] == green[fade] && shown->rgba[1] == red[fade]);
        if (!n) CHECK(shown->rgba[4] == 0x43B27589 && shown->rgba[7] == 0x8A566DFF);
        for (int k : {2,3,5,6}) CHECK(shown->rgba[k] == original.rgba[k]);
        CHECK(source.rgba == original.rgba);
        CHECK(!painter.present(a,token,n+1,*shown,owners)); // never tint twice
        CHECK(painter.present(a,token,n+1,source,owners)->rgba[0] == green[fade]);
    }
    // A delayed confirmed display reads the right snapshot, not the newest tint.
    CHECK(painter.present(a,first,11,source,owners)->rgba[1] == red[0]);
    CHECK(painter.present(a,first,11,source,{}) == &source);
    CHECK(!painter.present(a,first,11,source,std::span(owners).first(7)));
    Image bad = source;
    bad.width = UINT32_MAX;
    CHECK(!painter.present(a,first,11,bad,owners));
    std::array<FighterPixel,8> unknown{};
    CHECK(painter.present(a,first,11,source,unknown) == &source);
    // Two viewports can have different occlusion at the same simulation tick.
    auto second = owners;
    second[0].owner = 1;
    CHECK(painter.present(a,first,11,source,second)->rgba[0] == red[0]);
    CHECK(a.start(stock()) && !painter.present(a,first,11,source,owners));
    auto s = sample(14);
    CHECK(a.tick(0,s.pads,s.actors,e));
    CHECK(painter.present(a,a.picture(),1,source,owners) == &source);
    CHECK(!painter.present(a,first,1,source,owners)); // same frame in a new match
    RuntimeAdapter other;
    CHECK(other.start(d,setup()) && other.tick(0,s.pads,s.actors,e));
    CHECK(!painter.present(a,other.picture(),1,source,owners));
}

void tint_correction() {
    RuntimeAdapter a;
    CHECK(a.start(legacy(),setup()));
    LandingFlash painter;
    Controls c;
    c.l_cancel[0].configure(true);
    c.switches.jump_grab = true;
    CHECK(c.buttons[0].configure(2));
    Effects e;
    auto run = [&](int n, bool wrong) {
        auto t = sample(n,wrong);
        c.push(t.pads,{t.actors[0].hitlag,t.actors[1].hitlag});
        CHECK(a.corrected(n+1,c,t.actors,e));
    };
    for (int i=0;i<8;++i) run(i,false);
    const auto saved = c;
    for (int i=8;i<15;++i) run(i,true);
    const auto discarded = a.picture();
    CHECK(e[0].flash.r == 1 && !painter.present(a,discarded,8,original,owners));
    c = saved;
    for (int i=8;i<15;++i) run(i,false);
    const auto corrected = a.picture();
    CHECK(corrected.frame == discarded.frame && corrected.id != discarded.id);
    CHECK(!painter.present(a,discarded,15,original,owners));
    auto shown = painter.present(a,corrected,15,original,owners);
    CHECK(shown && shown->rgba[0] == 0x22D836FF && shown->rgba[1] == original.rgba[1]);
    for (int i=15;i<32;++i) run(i,false);
    CHECK(!painter.present(a,corrected,32,original,owners)); // outside the retained history
}

#ifdef S4_TEST_WHO
// The test launcher checks the fixture's symbol and size. No retail mapping.
struct Participant { float x, vx; uint32_t hits; };
static_assert(sizeof(Participant)==12);
uint32_t actor(int slot) { return S4_TEST_WHO + slot * sizeof(Participant); }
float read(uint32_t p) { return std::bit_cast<float>(os::rd32(p)); }
void write(uint32_t p, float v) { os::wr32(p,std::bit_cast<uint32_t>(v)); }
using Hashes = std::array<driver::Hashes,frames>;
Hashes linked(const char* image, bool vanilla, bool predicted) {
    RuntimeAdapter a;
    CHECK(a.start(vanilla ? stock() : legacy(),setup()) && driver::start(image,{}));
    Hashes log{};
    int calls = 0;
    auto step = [&](int n, bool wrong) {
        auto t = sample(n,wrong);
        for (int i=0;i<2;++i) t.actors[i].speed = read(actor(i)+offsetof(Participant,vx));
        auto sink = [&](const Effects& e) {
            ++calls;
            CHECK(!vanilla);
            if (!wrong) check_effects(n,e);
            if (wrong && n == 14) CHECK(e[0].flash.r == 1 && e[0].landing_lag == 19);
            for (int i=0;i<2;++i) {
                const auto x = actor(i)+offsetof(Participant,x);
                const auto vx = actor(i)+offsetof(Participant,vx);
                if (e[i].reversed) write(vx,e[i].speed);
                if (e[i].dodge_velocity) write(vx,e[i].dodge_velocity->x);
                if (e[i].contact.kind != DodgeLanding::None) write(vx,e[i].contact.ground_speed);
                if (e[i].shift.x) write(x,read(x)+e[i].shift.x);
                if (e[i].launch) write(vx,e[i].launch->x);
            }
        };
        CHECK(a.drive(t.pads,t.actors,sink) == driver::Step::Done);
        CHECK(a.frame() == driver::frame() && a.frame() == uint64_t(n+1));
        log[n] = driver::hashes();
    };
    for (int n=0;n<8;++n) step(n,false);
    if (predicted) {
        for (int n=8;n<15;++n) step(n,true);
        const auto discarded = log[10];
        CHECK(a.rewind(8) && driver::frame() == 8 && !a.rewind(14));
        for (int n=8;n<15;++n) step(n,false);
        CHECK(discarded != log[10]);
    } else for (int n=8;n<15;++n) step(n,false);
    for (int n=15;n<frames;++n) step(n,false);
    CHECK(calls == (vanilla ? 0 : frames + (predicted ? 7 : 0)));
    // In this fixture Start+A asks the guest to exit. A failed simulation
    // step must leave both timelines at the last committed frame.
    auto end = sample(0);
    end.pads.player[0].buttons = os::PAD_PLUS | os::PAD_A;
    CHECK(a.drive(end.pads,end.actors,[](const Effects&){}) == driver::Step::Ended);
    CHECK(driver::frame() == frames && a.frame() == frames && driver::hashes() == log.back());
    return log;
}
void fixture(const char* image) {
    Hashes baseline{};
    CHECK(driver::start(image,{}));
    for (int n=0;n<frames;++n) {
        driver::capture();
        CHECK(driver::step(sample(n).pads) == driver::Step::Done);
        baseline[n] = driver::hashes();
    }
    CHECK(linked(image,true,false) == baseline);
    const auto straight = linked(image,false,false);
    CHECK(straight[3].memory != baseline[3].memory && straight[3].drawn != baseline[3].drawn);
    CHECK(straight == linked(image,false,true));
    std::puts("PASS synthetic driver, 32 stock frames, changed guest motion, 32 matching corrected Legacy frames");
#ifdef S4_TEST_SCANBUF
    // Separate synthetic memory arena. Feed the real CPU scanout on both
    // screens with explicit RGBA8 words before checking the presentation sink.
    CHECK(state::init());
    for (unsigned i=0;i<original.rgba.size();++i) os::wr32(S4_TEST_SCANBUF + 4*i,original.rgba[i]);
    gfx::Scanout scan;
    for (uint32_t target : {1u,4u}) {
        const uint32_t copy[] = {gfx::head(gfx::TO_SCREEN,9),S4_TEST_SCANBUF,4,2,4,16,0,0,0x1A,target};
        CHECK(scan.submit(copy,10));
    }
    const uint32_t swap[] = {gfx::head(gfx::SWAP,0)};
    CHECK(scan.submit(swap,1));
    const auto memory = state::hash_memory();
    for (uint32_t target : {1u,4u}) {
        const auto* view = scan.presented(target);
        CHECK(view && view->rgba == original.rgba);
        tint_pixels(*view);
    }
    CHECK(memory == state::hash_memory());
    std::puts("PASS RGBA8 TV and GamePad scanout, independent tints, unchanged guest memory");
#endif
}
#endif
}
static void cardinal_dodge_corrections() {
    // A wrong horizontal prediction is replaced by a vertical dodge. The
    // other seat's slide must stay unchanged all the way through landing.
    for (auto origin : {DodgeOrigin::Airborne,DodgeOrigin::JumpTakeoff})
    for (int remote : {0,1}) for (float dir : {-1.f,1.f}) for (float zero : {-0.f,0.f}) {
        RuntimeAdapter a;
        auto cfg = setup();
        CHECK(a.start(Descriptor{},cfg));
        const float speed = cfg.rules.air_dodge_speed;
        auto replay = [&](bool predicted) {
            Controls c;
            for (int tick=0; tick<7; ++tick) {
                Trace t;
                for (int i : {0,1}) {
                    auto& e = t.actors[i];
                    auto& p = t.pads.player[i];
                    const bool vertical = !predicted && i == remote;
                    p.left_x = vertical ? zero : dir;
                    p.left_y = vertical ? -1.f : zero;
                    p.buttons = os::PAD_R;
                    e.origin = origin;
                    e.can_dodge = true;
                    e.dodge = tick ? DodgeTick::Hold : DodgeTick::Begin;
                    if (tick==6) e.contact = DodgeContact::LandFloor;
                }
                Effects out;
                c.push(t.pads);
                CHECK(a.corrected(tick+1,c,t.actors,out));
                for (int i : {0,1}) {
                    const auto& f = out[i];
                    const bool vertical = !predicted && i == remote;
                    const float vx = vertical ? 0.f : dir*speed;
                    if (tick < 6) {
                        CHECK(f.dodge_velocity && f.dodge_velocity->x == vx);
                        CHECK(f.dodge_velocity->y == (vertical ? -speed : 0.f));
                    } else {
                        CHECK(!f.dodge_velocity && f.contact.ground_speed == vx);
                        const auto slide = origin == DodgeOrigin::Airborne
                            ? DodgeLanding::Waveland : DodgeLanding::Wavedash;
                        CHECK(f.contact.kind == (vertical ? DodgeLanding::Special : slide));
                    }
                }
            }
        };
        replay(true);
        const auto stale = a.picture();
        replay(false);
        RuntimeAdapter::Tints tints;
        CHECK(a.frame()==7 && !a.tints(stale,tints));
    }
}
static void dash_links() {
    auto cfg = setup();
    for (auto& p : cfg.players) p.grab_buttons = os::PAD_ZR;
    for (int direction : {-1, 1}) for (int slot : {0, 1}) {
        RuntimeAdapter a;
        Trace t;
        Effects out;
        auto& e = t.actors[slot];
        e.facing = direction;
        e.speed = 1.5f * direction;
        e.can_redash = e.can_extend_dash = e.can_pivot_grab = true;
        auto tick = [&](float axis, uint32_t buttons = 0) {
            t.pads.player[slot].left_x = axis * direction;
            t.pads.player[slot].buttons = buttons;
            CHECK(a.tick(a.frame(), t.pads, t.actors, out));
            CHECK(out[1-slot].turn == Turn::None);
            return out[slot].turn;
        };
        CHECK(a.start(legacy(),cfg));
        CHECK(tick(1) == Turn::None && tick(1) == Turn::None);
        CHECK(tick(.4f) == Turn::None && tick(1) == Turn::None);
        CHECK(tick(0) == Turn::None && tick(.4f) == Turn::None);
        CHECK(tick(1) == Turn::Foxtrot && tick(1) == Turn::None);
        CHECK(tick(0) == Turn::None && tick(1) == Turn::Foxtrot);
        e.can_extend_dash = false;
        CHECK(tick(-1) == Turn::None);
        CHECK(tick(0) == Turn::None);
        e.can_extend_dash = true;
        e.can_pivot = true;
        const auto start = a.frame();
        CHECK(tick(-1,os::PAD_ZR) == Turn::PivotGrab);
        CHECK(out[slot].facing == -direction && out[slot].speed == e.speed);
        e.eligible_press = os::PAD_ZR;
        CHECK(tick(0,os::PAD_ZR) == Turn::None && !out[slot].press.buttons);
        CHECK(a.restore(start));
        CHECK(tick(-1) == Turn::ReverseDash);
        e.facing = -direction;
        CHECK(tick(0,os::PAD_ZR) == Turn::PivotGrab);
        CHECK(out[slot].facing == -direction);
        CHECK(a.restore(start+1));
        e.can_pivot_grab = false;
        CHECK(tick(0,os::PAD_ZR) == Turn::PivotSlide);
        CHECK(a.restore(start));
        e.facing = direction;
        e.can_pivot_grab = e.can_jump = true;
        CHECK(tick(-1,os::PAD_X | os::PAD_ZR) == Turn::ReverseJump);
        CHECK(a.restore(start));
        CHECK(tick(-1) == Turn::ReverseDash);
        e.new_stock = true;
        CHECK(tick(0,os::PAD_ZR) == Turn::None);
        e.new_stock = false;
        CHECK(a.start(stock()));
        CHECK(tick(-1,os::PAD_ZR) == Turn::None);
        CHECK(tick(0) == Turn::None && tick(1) == Turn::None);
    }
}
void interrupted_landing() {
    constexpr gameplay::LCancelFlash hit{.12f, 1.f, .12f, .85f};
    constexpr gameplay::LCancelFlash miss{1.f, .06f, .05f, .85f};
    for (bool corrected : {false,true}) for (bool gap : {false,true})
    for (int i : {0,1}) {
        auto d = legacy();
        d.manual_l_cancel = 3;
        RuntimeAdapter a;
        CHECK(a.start(d,setup()));
        Controls c{};
        c.switches.jump_grab = true;
        CHECK(c.buttons[0].configure(d.action_buffer[0]));
        for (auto& timer : c.l_cancel) timer.configure(true);
        Trace t;
        Effects out{};
        auto step = [&] {
            if (corrected) {
                c.push(t.pads);
                CHECK(a.corrected(int(a.frame()+1),c,t.actors,out));
            } else CHECK(a.tick(a.frame(),t.pads,t.actors,out));
        };
        t.pads.player[0].left_trigger = .7f;
        t.pads.player[1].buttons = os::PAD_L;
        step();
        auto before = c;
        t.actors[i].present = !gap;
        t.actors[i].new_stock = !gap;
        step();
        t.actors[i].present = true;
        t.actors[i].new_stock = false;
        for (auto& actor : t.actors) actor.landing = Aerial::Neutral;
        step();
        CHECK(out[i].landing_lag == (i?23:19) && out[i].flash == miss);
        CHECK(out[1-i].landing_lag == (i?9:11) && out[1-i].flash == hit);
        for (auto& actor : t.actors) actor.landing.reset();
        const auto held = t.pads;
        t.pads.player[i] = os::Pad{held.player[i].kind};
        step();
        t.pads = held;
        t.actors[i].landing = Aerial::Neutral;
        step();
        CHECK(out[i].landing_lag == (i?11:9) && out[i].flash == hit);

        // Rewind to before the ownership change. This time release
        // during the last ownerless tick or before the direct replacement.
        if (!corrected) CHECK(a.restore(1));
        c = before;
        t.actors[i].landing.reset();
        t.actors[i].present = !gap;
        t.pads.player[i] = os::Pad{held.player[i].kind};
        if (corrected) {
            c.push(t.pads);
            CHECK(a.frame() == 5 && a.corrected(2,c,t.actors,out) && a.frame() == 2);
        } else step();
        t.actors[i].present = true;
        t.actors[i].new_stock = !gap;
        t.pads = held;
        step();
        t.actors[i].new_stock = false;
        t.actors[i].landing = Aerial::Neutral;
        step();
        CHECK(out[i].landing_lag == (i?11:9) && out[i].flash == hit);
    }
}

void interrupted_buttons() {
    for (int slot : {0,1}) for (bool gap : {false,true}) for (bool dodge : {false,true}) {
        RuntimeAdapter a;
        CHECK(a.start(legacy(),setup()));
        Trace t;
        Effects out{};
        auto& pad = t.pads.player[slot];
        auto& e = t.actors[slot];
        auto tick = [&] { CHECK(a.tick(a.frame(),t.pads,t.actors,out)); };
        pad.buttons = os::PAD_R;
        tick();
        if (gap) {
            e.present = false;
            tick();
            e.present = true;
        }
        e.new_stock = !gap;
        e.eligible_press = os::PAD_R | os::PAD_A;
        if (dodge) {
            e.can_dodge = true;
            e.dodge = DodgeTick::Begin;
            e.origin = DodgeOrigin::Airborne;
            pad.left_x = 1;
        } else pad.buttons |= os::PAD_A;
        tick();
        CHECK(!out[slot].dodge_velocity);
        CHECK(out[slot].press.buttons == (dodge ? 0u : uint32_t(os::PAD_A)));
        e.new_stock = false;
        pad.buttons = 0;
        tick();
        CHECK(!out[slot].press.buttons && !out[slot].dodge_velocity);
        pad.buttons = os::PAD_R;
        tick();
        CHECK(out[slot].dodge_velocity.has_value() == dodge);
        CHECK(out[slot].press.buttons == (dodge ? 0u : uint32_t(os::PAD_R)));
    }
}

int main(int argc, char** argv) {
    interrupted_landing();
    interrupted_buttons();
    paired_jump_windows();
    cardinal_dodge_corrections();
    dash_links();
    profiles();
    corrections();
    malformed_corrections();
    eligibility();
    tint_pixels(original);
    tint_correction();
#ifdef S4_TEST_WHO
    if (argc != 2) return 2;
    fixture(argv[1]);
#else
    (void)argv;
    if (argc != 1) return 2;
#endif
    std::printf("PASS %u fighter adapter checks\n",checks);
}
