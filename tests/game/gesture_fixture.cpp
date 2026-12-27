// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -I runtime/ppc tests/game/gesture_fixture.cpp -o gestures
// Actual options, normalized pads and runtime adapter. The fighter/stage events
// and common attributes below are fixture inputs, not retail action bindings.
#include "../../game/runtime_adapter.h"
#include "../../game/presentation/options.h"
#include "../../host/driver_pad.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using namespace os;
unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

struct Store : presentation::OptionStore {
    std::string load(const std::string&) override { return {}; }
    bool save(const std::string&,const std::string&) override { return true; }
};
struct Match {
    Store storage;
    presentation::OptionsMenu menu;
    mu_net::SessionDescriptor desc;
    RuntimeAdapter adapter;
    Controls pushed;
    Match(unsigned mask = 0, bool vanilla = false) {
        namespace ui = presentation;
        desc.profile = vanilla ? Profile::Vanilla : Profile::Legacy;
        CHECK(menu.open(storage,{},desc.profile));
        auto tap = [&](int i, uint32_t button) {
            ui::MenuInput in{};
            in.plugged[i] = true;
            in.pressed[i] = button;
            menu.tick(in);
        };
        // P1 maps A to jump, P2 retains A. Buffer age is 3 and 4 respectively.
        tap(0,ui::MENU_RIGHT);
        tap(0,ui::MENU_RIGHT);
        for (int i : {0,1}) {
            tap(i,ui::MENU_JUMP);
            tap(i,ui::MENU_DOWN);
            for (int n = 0; n < 3+i; ++n) tap(i,ui::MENU_RIGHT);
        }
        tap(1,ui::MENU_JUMP);
        for (unsigned bit = 1; bit <= 16; bit *= 2) {
            if (bit & mask) tap(1,ui::MENU_RIGHT);
            tap(1,ui::MENU_DOWN);
        }
        CHECK(menu.apply(desc) == !vanilla);
        CHECK(desc.cancel_switches == (vanilla ? 0 : mask));
        MatchSetup cfg;
        cfg.rules.air_dodge_speed = 3.1f;
        cfg.rules.air_dodge_decay = .9f;
        cfg.rules.air_dodge_landing_lag = 10;
        for (int i : {0,1}) {
            CHECK(desc.action_buffer[i] == (vanilla ? 0 : 3+i));
            CHECK(pushed.buttons[i].configure(desc.action_buffer[i]));
            cfg.players[i].flick = .7f;
            cfg.players[i].neutral = .2f;
            cfg.players[i].jump_buttons = PAD_X;
        }
        CHECK(adapter.start(desc,cfg));
    }
    driver::Pads pads(int sign, float x, uint32_t buttons, float y = 0) const {
        driver::Pads result{};
        for (int i : {0,1}) {
            const Pad raw{i ? PadKind::Pro : PadKind::GameCube,
                          !i && (buttons & PAD_X) ? (buttons & ~PAD_X) | PAD_A : buttons,
                          (i ? -sign : sign)*x,y};
            host::pad_wire::Bytes bytes;
            CHECK(host::pad_wire::pack(menu.remap(i,raw),bytes));
            CHECK(host::pad_wire::unpack(bytes,result.player[i]));
            if (desc.profile == Profile::Legacy) CHECK(result.player[i].buttons == buttons);
        }
        return result;
    }
    static Events actors(int sign, FighterEvents event) {
        event.present = true;
        Events out{event,event};
        for (int i : {0,1}) {
            out[i].facing = i ? -sign : sign;
            out[i].speed = out[i].facing * 2.5f;
        }
        return out;
    }
    Effects step(int sign, float x, uint32_t buttons, FighterEvents event, float y = 0) {
        Effects out;
        CHECK(adapter.tick(adapter.frame(),pads(sign,x,buttons,y),actors(sign,event),out));
        return out;
    }
};

void switches() {
    constexpr Cancel actions[]{Cancel::JumpGrab,Cancel::JumpUpSmash,Cancel::GlideToss,
                               Cancel::Teeter,Cancel::Taunt};
    for (unsigned mask = 0; mask < 32; ++mask) {
        Match m(mask);
        for (int j = 0; j < 5; ++j) {
            FighterEvents e;
            e.new_stock = true;
            e.eligible_press = PAD_B;
            e.cancel = actions[j];
            const auto out = m.step(1,0,PAD_B,e);
            for (const auto& f : out) CHECK(bool(f.press.buttons) == bool(mask & (1u<<j)));
            e.new_stock = false;
            for (const auto& f : m.step(1,0,PAD_B,e)) CHECK(!f.press.buttons);
        }
    }
    Match stock(31,true);
    CHECK(stock.menu.remap(0,{PadKind::Pro,PAD_A}).buttons == PAD_A);
    FighterEvents e;
    e.can_turn = e.can_jump = e.can_pivot = true;
    e.eligible_press = PAD_B;
    for (const auto& f : stock.step(1,-1,PAD_X|PAD_B,e))
        CHECK(f.turn == Turn::None && !f.press.buttons);
}

void gestures(int sign) {
    FighterEvents turn;
    turn.can_turn = turn.can_jump = turn.can_pivot = true;
    for (int mode = 0; mode < 5; ++mode) {
        Match m;
        for (const auto& f : m.step(sign,-.69f,0,turn)) CHECK(f.turn == Turn::None);
        for (const auto& f : m.step(sign,-.7f,0,turn)) CHECK(f.turn == Turn::ReverseDash);
        const auto out = m.step(-sign,mode == 0 ? 1.f : mode == 1 ? .2f : mode == 2 ? .21f :
                                mode == 3 ? 0.f : -1.f,mode == 3 ? PAD_X : 0,turn);
        for (const auto& f : out)
            CHECK(f.turn == (mode == 1 ? Turn::PivotSlide : mode == 3 ? Turn::ReverseJump :
                             mode == 4 ? Turn::ReverseDash : Turn::None));
        if (mode != 4)
            for (const auto& f : m.step(-sign,0,0,turn)) CHECK(f.turn == Turn::None);
    }
    for (bool bounce : {false,true}) for (bool eligible : {false,true}) for (bool expired : {false,true}) {
        Match m;
        FighterEvents e;
        e.reversible = eligible;
        e.special = SpecialPhase::Before;
        m.step(sign,bounce ? -1 : 0,0,e);
        e.special = SpecialPhase::Start;
        m.step(sign,0,PAD_B,e);
        if (expired) m.step(sign,0,0,{});
        e.special = SpecialPhase::After;
        const auto checkpoint = m.adapter.frame();
        for (int replay : {0,1}) {
            if (replay) CHECK(m.adapter.restore(checkpoint));
            const auto out = m.step(sign,bounce ? 1 : -1,PAD_B,e);
            for (int i : {0,1}) {
                const int face = i ? -sign : sign;
                CHECK(out[i].reversed == (eligible && !expired));
                if (out[i].reversed)
                    CHECK(out[i].speed == -2.5f*face && out[i].facing == (bounce ? face : -face));
            }
            m.step(sign,0,0,e);
            for (const auto& f : m.step(sign,bounce ? 1 : -1,0,e)) CHECK(!f.reversed);
        }
    }
    for (unsigned age : {0u,1u,2u}) for (bool held : {false,true}) {
        Match m;
        FighterEvents e;
        e.dash.up_smash = held;
        m.step(sign,0,0,e);
        e.dash = {age,true,true,true,true,false};
        const auto out = m.step(sign,-1,0,e);
        for (int i : {0,1}) {
            CHECK(out[i].dacus == (!held && age < 2));
            if (out[i].dacus) CHECK(out[i].speed == (i ? -sign : sign)*2.5f);
        }
        for (const auto& f : m.step(sign,0,0,e)) CHECK(!f.dacus);
    }
}

void mixed(int sign) {
    Match m;
    FighterEvents e;
    e.can_turn = e.can_pivot = e.can_jump = true;
    for (const auto& f : m.step(sign,-1,0,e)) CHECK(f.turn == Turn::ReverseDash);
    for (const auto& f : m.step(-sign,0,0,e)) CHECK(f.turn == Turn::PivotSlide);
    e.dash = {0,true,true,true,true,false};
    e.dodge = DodgeTick::Begin;
    e.origin = DodgeOrigin::Airborne;
    e.contact = DodgeContact::PassedPlatform;
    e.can_dodge = true;
    // A simultaneous attack cancel and jump must not take a dodge's tick.
    for (const auto& f : m.step(-sign,-.8f,PAD_R|PAD_X,e,-.6f)) {
        CHECK(f.dodge_velocity && !f.dacus && f.turn == Turn::None);
        CHECK(f.contact.kind == DodgeLanding::None);
    }
    for (int pass = 0; pass < 3; ++pass) {
        if (pass) CHECK(m.adapter.restore(3));
        FighterEvents next;
        next.dodge = pass ? DodgeTick::Decay : DodgeTick::Interrupt;
        next.contact = DodgeContact::Wall;
        next.dash = {1,true,true,true,true,false};
        for (const auto& f : m.step(-sign,0,0,next))
            CHECK(!f.dacus && bool(f.dodge_velocity) == bool(pass));
        next.dodge = DodgeTick::Hold;
        next.contact = DodgeContact::LandPlatform;
        const auto land = m.step(-sign,0,0,next);
        for (int i : {0,1}) {
            const auto& result = land[i].contact;
            CHECK(result.kind == (pass ? DodgeLanding::Waveland : DodgeLanding::None));
            if (pass) CHECK(result.lag == 10 && std::abs(result.ground_speed -
                                                        (i ? -sign : sign)*2.232f) < .0001f);
        }
        for (const auto& f : m.step(-sign,0,0,next)) CHECK(f.contact.kind == DodgeLanding::None);
        next = {};
        next.reversible = true;
        next.special = SpecialPhase::Before;
        m.step(-sign,-1,0,next);
        next.special = SpecialPhase::Start;
        m.step(-sign,0,PAD_B,next);
        next.special = SpecialPhase::After;
        next.dash = {0,true,true,true,true,false};
        const auto finish = m.step(-sign,1,0,next);
        for (int i : {0,1}) {
            const int face = i ? sign : -sign;
            CHECK(finish[i].reversed && !finish[i].dacus);
            CHECK(finish[i].facing == face && finish[i].speed == -face*2.5f);
        }
    }
}

void correction(int sign, bool slide) {
    Match m;
    const uint32_t button = slide ? PAD_R : PAD_X;
    auto tick = [&](int n, uint32_t keys, FighterEvents e) {
        auto pads = m.pads(sign,-.8f,keys,-.6f);
        m.pushed.push(pads);
        Effects out;
        CHECK(m.adapter.corrected(n,m.pushed,Match::actors(sign,e),out));
        return out;
    };
    tick(1,button,{});
    tick(2,0,{});
    const auto before = m.pushed;
    FighterEvents action;
    action.can_turn = action.can_jump = action.can_pivot = true;
    action.dodge = slide ? DodgeTick::Begin : DodgeTick::None;
    action.can_dodge = true;
    action.origin = DodgeOrigin::JumpTakeoff;
    // Release the stick before the action tick so both flicks are fresh.
    for (int replay = 0; replay < 3; ++replay) {
        m.pushed = before;
        m.pushed.push(m.pads(sign,0,0));
        Effects out;
        CHECK(m.adapter.corrected(3,m.pushed,Match::actors(sign,{}),out));
        const bool accepted = replay != 0;
        out = tick(4,accepted ? button | PAD_B : PAD_B,action);
        for (const auto& f : out) {
            CHECK(bool(f.dodge_velocity) == (slide && accepted));
            CHECK(f.turn == (slide && accepted ? Turn::None : accepted ? Turn::ReverseJump : Turn::ReverseDash));
        }
        FighterEvents next;
        next.eligible_press = button;
        if (slide) {
            next.dodge = DodgeTick::Hold;
            next.contact = DodgeContact::LandFloor;
        }
        out = tick(5,0,next);
        for (int i : {0,1}) {
            if (slide && accepted) {
                CHECK(out[i].contact.kind == DodgeLanding::Wavedash);
                CHECK(std::abs(out[i].contact.ground_speed + (i ? -sign : sign)*2.48f) < .0001f);
            } else CHECK(out[i].press.buttons == (i ? button : 0u));
        }
        next.dodge = DodgeTick::None;
        for (const auto& f : tick(6,0,next)) CHECK(!f.press.buttons);
        next.eligible_press = PAD_B;
        for (const auto& f : tick(7,0,next)) CHECK(f.press.buttons == PAD_B && f.press.age == 3);
    }
}
} // namespace

int main() {
    switches();
    for (int sign : {-1,1}) {
        gestures(sign);
        mixed(sign);
        for (bool slide : {false,true}) correction(sign,slide);
    }
    std::printf("PASS %u gesture checks, both ports and facings, 32 masks, corrected and replayed inputs\n",checks);
}
