// SPDX-License-Identifier: GPL-3.0-or-later
// Both players in the options, saved, restarted and used by the existing landing and buffer code.
#include "../../game/presentation/options.h"
#include "../../game/runtime_adapter.h"
#include "cases.h"
#include <cstring>
#include <map>

using namespace presentation;
using namespace os;
namespace {
struct Files final : OptionStore {
    std::map<std::string, std::string> text;
    int reads = 0, writes = 0;
    bool broken = false;
    std::string load(const std::string& name) override { ++reads; return text.contains(name) ? text[name] : ""; }
    bool save(const std::string& name, const std::string& t) override {
        ++writes;
        if (!broken) text[name] = t;
        return !broken;
    }
};
constexpr Events nothing{};
Events only(int port, Event e) { Events out{}; out[port] = e; return out; }
struct Screen {
    Files files;
    MenuPads pads;
    OptionsMenu menu;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};
    Screen() { CHECK(start()); }
    bool start(Profile profile = Profile::Legacy, std::array<std::string, 2> names = {"AAA", "BBB"}) {
        const bool ok = menu.open(files, names, profile);
        CHECK(frame() == nothing);
        return ok;
    }
    Events frame() { return menu.tick(pads.read(held)); }
    Events press(int port, uint32_t button) {
        held.player[port].buttons = button;
        const auto e = frame();
        held.player[port].buttons = 0;
        CHECK(frame() == nothing);
        return e;
    }
    void go(int port, const std::string& id) {
        for (int i = 0; i < OPTIONS && menu.view(port).id != id; ++i) press(port, PAD_DOWN);
        CHECK(menu.view(port).id == id);
    }
    void set(int port, const std::string& id, int value) {
        go(port, id);
        for (int i = 0; i < 11 && menu.view(port).value != value; ++i) press(port, PAD_RIGHT);
        CHECK(menu.value(port, id) == value);
    }
    bool standard(int port) const {
        for (const auto& o : options) if (menu.value(port, o.id) != o.standard) return false;
        return true;
    }
    // Every option in the same order as the table, as one string.
    std::string all(int port) const {
        std::string s;
        for (const auto& o : options) s += std::to_string(*menu.value(port, o.id)) + " ";
        return s;
    }
};

void navigation() {
    for (int me : {0, 1}) {
        Screen s;
        const auto other = s.menu.view(1 - me);
        CHECK(s.standard(me) && s.menu.view(me) == OptionView{Page::Controls, "a", 0});
        for (int i = 1; i <= OPTIONS; ++i) CHECK(s.press(me, PAD_DOWN) == only(me, Event::Preview) && s.menu.view(me).id == options[i % OPTIONS].id);
        for (int i = OPTIONS - 1; i >= 0; --i) CHECK(s.press(me, PAD_UP) == only(me, Event::Preview) && s.menu.view(me).id == options[i].id);
        for (const char* id : {"manual_landing", "jump_grab", "a"}) CHECK(s.press(me, PAD_R) == only(me, Event::Preview) && s.menu.view(me).id == id);
        for (const char* id : {"jump_grab", "manual_landing", "a"}) CHECK(s.press(me, PAD_L) == only(me, Event::Preview) && s.menu.view(me).id == id);
        CHECK(s.menu.view(me).page == Page::Controls && s.menu.view(1 - me) == other);
        s.go(me, "buffer");
        for (int v = 1; v <= 11; ++v) CHECK(s.press(me, PAD_RIGHT) == only(me, Event::Preview) && s.menu.view(me) == OptionView{Page::Assist, "buffer", v % 11});
        CHECK(s.press(me, PAD_LEFT) == only(me, Event::Preview) && s.menu.view(me).value == 10 && s.menu.value(1 - me, "buffer") == 0);
        for (uint32_t b : {PAD_LEFT | PAD_RIGHT, PAD_UP | PAD_X, uint32_t(PAD_A), uint32_t(PAD_PLUS), uint32_t(PAD_ZR)}) CHECK(s.press(me, b) == nothing);
        CHECK(!s.menu.value(2, "buffer") && !s.menu.value(-1, "buffer") && !s.menu.value(0, "nothing") && s.menu.view(2) == OptionView{});
    }
}
void scrolling() {
    for (int me : {0, 1}) {
        const auto moves = [&](uint32_t button, int frames, const char* from) {
            Screen s;
            s.go(me, from);
            s.held.player[me].buttons = button;
            int n = 0;
            for (int i = 0; i < frames; ++i) n += s.frame()[me] == Event::Preview;
            return n;
        };
        CHECK(moves(PAD_DOWN, 24, "a") == 1 && moves(PAD_DOWN, 25, "a") == 2 && moves(PAD_DOWN, 31, "a") == 3 && moves(PAD_DOWN, 61, "a") == 8);
        CHECK(moves(PAD_DOWN | PAD_ZR, 61, "a") == 20);
        CHECK(moves(PAD_RIGHT, 61, "buffer") == 8 && moves(PAD_RIGHT, 200, "rumble") == 1);
        Screen s;
        auto& pad = s.held.player[me];
        // On the stick a diagonal is the side it leans to, and letting go starts the wait again.
        pad.left_x = .7f; pad.left_y = -.8f;
        CHECK(s.frame() == only(me, Event::Preview) && s.menu.view(me).id == std::string("b"));
        for (int i = 0; i < 20; ++i) CHECK(s.frame() == nothing);
        pad.left_x = pad.left_y = 0;
        CHECK(s.frame() == nothing);
        pad.left_y = -1;
        CHECK(s.frame() == only(me, Event::Preview));
        for (int i = 0; i < 23; ++i) CHECK(s.frame() == nothing);
        const auto kind = pad.kind;
        pad = {};
        CHECK(s.frame() == nothing);
        pad = {kind};
        pad.left_y = 1;
        for (int i = 0; i < 31; ++i) CHECK(s.frame() == nothing);
    }
}
void held_on_reconnect() {
    for (int me : {0, 1}) for (bool swap : {false, true}) {
        Screen s;
        auto& pad = s.held.player[me];
        // The original owner explicitly sets A to B and holds to one
        // tick short of repeating. A replacement must not inherit that edit.
        pad.buttons = PAD_RIGHT;
        CHECK(s.frame() == only(me, Event::Preview));
        for (int i = 1; i < 24; ++i) CHECK(s.frame() == nothing);
        const auto kind = pad.kind;
        if (swap) {
            pad.kind = me ? PadKind::GameCube : PadKind::Pro;
        } else {
            pad = {};
            CHECK(s.frame() == nothing);
            pad = {kind};
        }
        pad.buttons = PAD_RIGHT | PAD_ZR;
        int edits = 0;
        for (int i = 0; i < 34; ++i) edits += s.frame() != nothing;
        CHECK(edits == 0 && s.menu.value(me, "a") == 1);
        CHECK(s.press(1-me, PAD_B) == only(1-me, Event::Back));
        pad.buttons = 0;
        CHECK(s.start() && s.menu.value(me, "a") == 1 && s.menu.value(1-me, "a") == 0);
        CHECK(s.press(me, PAD_RIGHT) == only(me, Event::Preview) && s.menu.value(me, "a") == 2);
    }
}
void resets() {
    for (int me : {0, 1}) {
        Screen s;
        s.set(me, "a", 3); s.set(me, "zr", 0); s.set(me, "buffer", 4); s.set(me, "rumble", 0); s.set(1 - me, "buffer", 7);
        s.go(me, "buffer");
        CHECK(s.press(me, PAD_X) == only(me, Event::Preview) && s.menu.value(me, "buffer") == 0 && s.menu.value(me, "rumble") == 0);
        CHECK(s.press(me, PAD_X) == nothing && s.press(me, PAD_Y) == only(me, Event::Preview) && s.menu.value(me, "rumble") == 1);
        CHECK(s.menu.value(me, "a") == 3 && s.menu.value(me, "zr") == 0 && s.menu.value(1 - me, "buffer") == 7);
        s.go(me, "x");
        CHECK(s.press(me, PAD_Y) == only(me, Event::Preview) && s.standard(me) && s.press(me, PAD_Y) == nothing);
    }
}
void deliberate_discard() {
    for (int me : {0, 1}) {
        Screen s;
        s.set(me, "buffer", 4);
        CHECK(s.menu.save() && s.files.writes == 1);
        s.set(me, "buffer", 6);
        auto& pad = s.held.player[me];
        const auto kind = pad.kind;
        pad = {};
        CHECK(s.frame() == nothing);
        pad = {kind, PAD_ZR | PAD_A};
        CHECK(s.frame() == nothing && s.frame() == nothing && s.menu.value(me, "buffer") == 6);
        pad.buttons = PAD_ZR;
        CHECK(s.frame() == nothing);
        pad.buttons |= PAD_A;
        CHECK(s.frame() == only(me, Event::Preview) && s.menu.value(me, "buffer") == 4);
        CHECK(s.menu.save() && s.files.writes == 1);
    }
}
void discard_after_failure() {
    Screen s;
    s.set(0, "a", 1);
    s.set(0, "buffer", 4);
    s.files.broken = true;
    CHECK(s.press(0, PAD_B) == only(0, Event::Back) && s.menu.save_failed());
    CHECK(s.press(0, PAD_ZR | PAD_A) == only(0, Event::Preview));
    CHECK(s.menu.save_failed() && s.menu.value(0, "a") == 1 && s.menu.value(0, "buffer") == 0);
    s.go(0, "a");
    CHECK(s.press(0, PAD_ZR | PAD_A) == only(0, Event::Preview));
    CHECK(!s.menu.save_failed() && s.menu.value(0, "a") == 0);
    s.set(0, "buffer", 2);
    CHECK(!s.menu.save_failed() && s.files.writes == 1);
    CHECK(s.press(0, PAD_B) == only(0, Event::Back) && s.menu.save_failed() && s.files.writes == 2);
}
void simultaneous_rules() {
    // Both players act on what was drawn before this frame, even though
    // their requests are applied in port order. A toggle is not two edits.
    for (int row = RULES; row < OPTIONS; ++row) {
        Screen s;
        const auto id = presentation::options[row].id;
        const auto tap = [&](uint32_t p1, uint32_t p2) {
            s.held.player[0].buttons = p1;
            s.held.player[1].buttons = p2;
            s.frame();
            s.held.player[0].buttons = s.held.player[1].buttons = 0;
            CHECK(s.frame() == nothing);
        };
        const auto expect = [&](int value) {
            mu_net::SessionDescriptor session;
            CHECK(s.menu.value(0, id) == value && s.menu.value(1, id) == value);
            CHECK(s.menu.apply(session) && session.cancel_switches == (value << (row - RULES)));
        };
        s.go(0, id);
        s.go(1, id);
        tap(PAD_RIGHT, PAD_RIGHT);
        expect(1);
        CHECK(s.menu.save() && s.files.writes == 1 && s.start());
        expect(1);
        s.go(0, id);
        s.go(1, id);
        tap(PAD_LEFT, PAD_LEFT);
        expect(0);
        tap(PAD_RIGHT, PAD_LEFT);
        expect(1);
        tap(PAD_Y, PAD_RIGHT);  // P2 also saw the switch on before P1 reset the page
        expect(0);
        tap(PAD_RIGHT, PAD_X);  // P2's explicit reset takes precedence
        expect(0);
    }
    Screen s;
    s.go(0, "jump_grab");
    s.go(1, "taunt_cancel");
    s.held.player[0].buttons = s.held.player[1].buttons = PAD_RIGHT;
    s.frame();
    mu_net::SessionDescriptor d;
    CHECK(s.menu.apply(d) && d.cancel_switches == 17); // independent rows still combine
}
void isolation_after_restart() {
    Screen s;
    s.set(0, "manual_landing", 1); s.set(0, "a", 2); s.set(1, "buffer", 5); s.set(1, "taunt_cancel", 1); s.set(0, "jump_grab", 1);
    CHECK(s.files.writes == 0 && s.menu.value(0, "taunt_cancel") == 1 && s.menu.value(1, "jump_grab") == 1);    // the rules are shared
    mu_net::SessionDescriptor d;
    CHECK(s.menu.apply(d) && d.cancel_switches == 17);
    const std::string one = s.all(0), two = s.all(1);
    CHECK(s.press(1, PAD_B) == only(1, Event::Back) && s.files.writes == 3 && s.press(0, PAD_B) == only(0, Event::Back) && s.files.writes == 3);
    s.menu = {};
    CHECK(s.start() && s.all(0) == one && s.all(1) == two && one != two);
    // Settings follow the name to the other port. A guest gets none of them and leaves none behind.
    CHECK(s.start(Profile::Legacy, {"BBB", "AAA"}) && s.all(0) == two && s.all(1) == one);
    const auto before = s.files.text;
    CHECK(s.start(Profile::Legacy, {"", "BBB"}) && s.menu.value(0, "manual_landing") == 0 && s.menu.value(0, "a") == 0);
    s.set(0, "buffer", 9);
    CHECK(s.press(0, PAD_B) == only(0, Event::Back) && s.files.text == before && s.menu.save());
    CHECK(s.start(Profile::Legacy, {"", ""}) && s.menu.value(0, "buffer") == 0);
    CHECK(!s.menu.open(s.files, {"AAA", "AAA"}) && !s.menu.open(s.files, {"rules", ""}) && !s.menu.open(s.files, {"A", "B"}, Profile(2)));
}
void damaged_and_failing_files() {
    Screen s;
    s.set(0, "buffer", 3); s.set(0, "a", 1);
    CHECK(s.menu.save());
    const auto good = s.files.text["AAA"];
    const auto damaged = [&](std::string text) {
        s.files.text["AAA"] = text;
        return s.start() && s.standard(0) && s.files.text["AAA"] == text;    // and it is not overwritten
    };
    for (size_t cut = 0; cut < good.size(); ++cut) CHECK(damaged(good.substr(0, cut)));
    const auto with = [&](const char* from, const char* to) { auto t = good; return t.replace(t.find(from), std::strlen(from), to); };
    CHECK(damaged(with("buffer 3", "buffer 11")) && damaged(with("buffer 3", "buffer -1")) && damaged(with("buffer 3", "buffer 259")));
    CHECK(damaged(with("options-1", "options-2")) && damaged(with("buffer", "bufer")) && damaged(good + "more 1\n") && damaged(with("a 1", "a one")));
    s.files.text["AAA"] = good;
    CHECK(s.start() && s.menu.value(0, "buffer") == 3);
    // Storage that fails keeps the setting for now and is tried again.
    s.files.broken = true;
    s.set(0, "buffer", 6);
    CHECK(s.press(0, PAD_B) == only(0, Event::Back) && !s.menu.save() && s.menu.value(0, "buffer") == 6 && s.files.text["AAA"] == good);
    s.files.broken = false;
    CHECK(s.menu.save() && s.files.text["AAA"] != good && s.start() && s.menu.value(0, "buffer") == 6);
}
void remapping() {
    for (int me : {0, 1}) {
        Screen s;
        Pad pad{me ? PadKind::Pro : PadKind::GameCube, 0, .5f, -.25f, 1, -1, .4f, .9f};
        const auto same = [](const Pad& a, const Pad& b) { return std::memcmp(&a, &b, sizeof a) == 0; };
        for (uint32_t b = 1; b <= PAD_STICK_R; b <<= 1) { pad.buttons = b; CHECK(same(s.menu.remap(me, pad), pad)); }
        // X shields, L jumps, and ZR does the same as A.
        s.set(me, "x", 4); s.set(me, "l", 2); s.set(me, "zr", 0);
        const auto to = [&](uint32_t b) { pad.buttons = b; return s.menu.remap(me, pad); };
        CHECK(to(PAD_X).buttons == PAD_L && to(PAD_L).buttons == PAD_X && to(PAD_ZR).buttons == PAD_A && to(PAD_A | PAD_ZR).buttons == PAD_A);
        CHECK(to(PAD_X | PAD_L | PAD_PLUS | PAD_UP | PAD_STICK_L).buttons == (PAD_X | PAD_L | PAD_PLUS | PAD_UP | PAD_STICK_L));
        CHECK(to(0).left_trigger == 0 && to(0).right_trigger == .9f && to(0).left_x == .5f && to(0).right_y == -1 && to(0).kind == pad.kind);
        pad.buttons = PAD_X;
        CHECK(same(s.menu.remap(1 - me, pad), pad) && same(s.menu.remap(2, pad), pad) && same(s.menu.remap(-1, pad), pad));
        s.set(me, "l", 5); s.set(me, "r", 4);
        CHECK(to(0).left_trigger == .9f && to(0).right_trigger == .4f);
        s.set(me, "r", 5);
        CHECK(to(0).left_trigger == 0 && to(0).right_trigger == .9f);
        // Whatever is mapped, the menu still answers to the real buttons.
        CHECK(s.press(me, PAD_Y) == only(me, Event::Preview) && s.standard(me));
        CHECK(s.menu.rumble(me));
        s.set(me, "rumble", 0);
        CHECK(!s.menu.rumble(me) && s.menu.rumble(1 - me) && !s.menu.rumble(2));
    }
}
// The descriptor starts Hero's own adapter. One player lands by hand, the other automatically.
void landing_and_buffer() {
    for (int me : {0, 1}) {
        Screen s;
        mu_net::SessionDescriptor d;
        d.manual_l_cancel = 3; d.cancel_switches = 31; d.action_buffer[0] = 9;
        CHECK(s.menu.apply(d) && d.manual_l_cancel == 0 && d.cancel_switches == 0 && d.action_buffer[0] == 0 && d.action_buffer[1] == 0);
        s.set(me, "manual_landing", 1); s.set(me, "buffer", 2); s.set(1 - me, "buffer", 10); s.set(me, "glide_toss", 1);
        CHECK(s.menu.apply(d) && d.manual_l_cancel == 1 << me && d.action_buffer[me] == 2 && d.action_buffer[1 - me] == 10 && d.cancel_switches == 4);
        gameplay::MatchSetup setup{};
        setup.rules.air_dodge_speed = 3.1f; setup.rules.air_dodge_decay = .9f; setup.rules.air_dodge_landing_lag = 10;
        for (auto& p : setup.players) { p.stats.landingairn_lag = 20; p.flick = .7f; p.neutral = .2f; }
        for (bool hit : {true, false}) {
            gameplay::RuntimeAdapter match;
            CHECK(match.start(d, setup));
            driver::Pads pads{{{PadKind::GameCube}, {PadKind::Pro}}};
            gameplay::Events fighters{};
            gameplay::Effects effects{};
            fighters[0].present = fighters[1].present = true;
            CHECK(match.tick(0, pads, fighters, effects));
            if (hit) pads.player[me].buttons = PAD_R;
            fighters[0].landing = fighters[1].landing = gameplay::Aerial::Neutral;
            CHECK(match.tick(1, pads, fighters, effects));
            CHECK(effects[me].landing_lag == (hit ? 10.f : 20.f) && effects[me].flash.amount > 0);
            CHECK(hit ? effects[me].flash.g == 1 : effects[me].flash.r == 1);
            CHECK(effects[1 - me].landing_lag == 10.f && effects[1 - me].flash.amount == 0);
        }
    }
}
void vanilla_bypass() {
    Screen s;
    s.set(0, "a", 5); s.set(0, "rumble", 0); s.set(1, "manual_landing", 1); s.press(0, PAD_B);
    const int reads = s.files.reads, writes = s.files.writes;
    CHECK(s.start(Profile::Vanilla));
    for (uint32_t b = 1; b <= PAD_STICK_R; b <<= 1) for (int port : {0, 1}) CHECK(s.press(port, b) == nothing);
    const Pad pad{PadKind::GameCube, PAD_A, 0, 0, 0, 0, .4f, .2f}, out = s.menu.remap(0, pad);
    CHECK(std::memcmp(&pad, &out, sizeof pad) == 0 && s.menu.view(0) == OptionView{} && s.standard(0) && !s.menu.rumble(0));
    mu_net::SessionDescriptor d;
    d.action_buffer[0] = 1;
    CHECK(!s.menu.apply(d) && d.action_buffer[0] == 1 && s.menu.save() && s.files.reads == reads && s.files.writes == writes);
    CHECK(s.start() && s.menu.value(0, "a") == 5);
    d.profile = Profile::Vanilla;
    CHECK(!s.menu.apply(d) && d.manual_l_cancel == 0);
}
} // namespace

int main() {
    return run_cases("option", {{"navigation", navigation}, {"scrolling", scrolling}, {"item and page resets", resets},
        {"held controls on reconnect and controller replacement", held_on_reconnect},
        {"deliberate page discard after reconnect", deliberate_discard},
        {"discard clears a failed save before a new edit", discard_after_failure},
        {"simultaneous edits to shared rules", simultaneous_rules},
        {"isolation after restart", isolation_after_restart}, {"damaged and failing files", damaged_and_failing_files},
        {"remapping and rumble", remapping}, {"landing and buffer", landing_and_buffer}, {"Vanilla bypass", vanilla_bypass}});
}
