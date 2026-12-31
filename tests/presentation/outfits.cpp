// SPDX-License-Identifier: GPL-3.0-or-later
// Two controllers on the outfit screen, from pads to view. No game, renderer or device is needed.
#include "cases.h"
#include "synthetic.h"
#include <limits>
#include <random>

using namespace presentation;
using namespace os;
namespace {
constexpr Events nothing{}, previews{Event::Preview, Event::Preview}, confirms{Event::Confirm, Event::Confirm};
Events only(int port, Event event) {
    Events e{};
    e[port] = event;
    return e;
}

// Player one holds a GameCube controller and player two a Pro, as in the other suites.
struct Screen {
    synthetic::Catalog catalog;
    MenuPads pads;
    OutfitSelect select;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};

    explicit Screen(bool open = true) {
        if (!open) return;
        CHECK(select.open(catalog));
        CHECK(frame() == previews);
    }
    Events frame() { return select.tick(pads.read(held)); }
    // Both players press in the same frame, then let go.
    Events tap(uint32_t one, uint32_t two) {
        held.player[0].buttons = one;
        held.player[1].buttons = two;
        const auto events = frame();
        held.player[0].buttons = held.player[1].buttons = 0;
        CHECK(frame() == nothing);
        return events;
    }
    Events press(int port, uint32_t button) { return port ? tap(0, button) : tap(button, 0); }
    View view(int port) const { return select.view(port); }
    // The fighter in focus with the outfit, costume, portrait and stock of one single slot.
    bool wears(int port, const std::string& fighter, int slot) const {
        const auto v = view(port);
        const auto id = "c" + std::to_string(slot), file = fighter + "-" + id;
        return v.focus == fighter && v.preview == Outfit{id, file + "-costume", file + "-portrait", file + "-stock",
                                                         synthetic::colors[slot]};
    }
    std::string saved(const std::string& tag, const std::string& fighter) const {
        const auto at = catalog.tags.find({tag, fighter});
        return at == catalog.tags.end() ? "" : at->second;
    }
};

void mirror_picks() {
    Screen s;
    CHECK(s.wears(0, "alpha", 0) && s.wears(1, "alpha", 1));
    CHECK(s.tap(PAD_RIGHT, PAD_RIGHT) == previews);
    CHECK(s.wears(0, "beta", 0) && s.wears(1, "beta", 1));
    CHECK(s.tap(PAD_A, PAD_A) == confirms);
    CHECK(s.wears(0, "beta", 0) && s.wears(1, "beta", 1));
    CHECK(s.view(0).confirmed && s.view(1).confirmed);
    for (int me : {0, 1}) {
        const auto other = s.view(1 - me);
        CHECK(s.press(me, PAD_B) == only(me, Event::Cancel) && !s.view(me).confirmed);
        CHECK(s.view(1 - me) == other);
        CHECK(s.press(me, PAD_A) == only(me, Event::Confirm));
    }
}

void independent_cycling() {
    Screen s;
    CHECK(s.press(1, PAD_LEFT) == only(1, Event::Preview) && s.wears(1, "beta", 0));
    // Opposite directions in the same frames.
    for (int i = 1; i <= 3; ++i) {
        CHECK(s.tap(PAD_X, PAD_Y) == previews);
        CHECK(s.wears(0, "alpha", i) && s.wears(1, "beta", 10 - i));
    }
    for (int i = 1; i <= 3; ++i) CHECK(s.tap(PAD_Y, PAD_X) == previews);
    CHECK(s.wears(0, "alpha", 0) && s.wears(1, "beta", 0));
    // One player at a time, then again on the same fighter. The other view must not move.
    for (bool mirror : {false, true}) {
        if (mirror) CHECK(s.press(1, PAD_RIGHT) == only(1, Event::Preview) && s.view(0).focus == "alpha" && s.view(1).focus == "alpha");
        for (int me : {0, 1})
            for (uint32_t button : {PAD_X, PAD_Y, PAD_R, PAD_L, PAD_A, PAD_X, PAD_B, PAD_B}) {
                const auto other = s.view(1 - me);
                CHECK(s.press(me, button)[1 - me] == Event::None && s.view(1 - me) == other);
            }
    }
}

void wraparound() {
    Screen s;
    s.press(1, PAD_RIGHT);
    const char* on[] = {"alpha", "beta"};
    for (int me : {0, 1}) {
        for (int i = 1; i <= 20; ++i) CHECK(s.press(me, PAD_X) == only(me, Event::Preview) && s.wears(me, on[me], i % 10));
        for (int i = 1; i <= 20; ++i) CHECK(s.press(me, PAD_Y) == only(me, Event::Preview) && s.wears(me, on[me], (20 - i) % 10));
        // Two fighters, so either side leads to the other one and back.
        for (uint32_t side : {PAD_LEFT, PAD_RIGHT}) {
            CHECK(s.press(me, side) == only(me, Event::Preview) && s.view(me).focus == on[1 - me]);
            CHECK(s.press(me, side) == only(me, Event::Preview) && s.view(me).focus == on[me]);
        }
        CHECK(s.wears(me, on[me], 0));
    }
}

void duplicate_picks() {
    Screen s;
    // Player two has c1, so player one passes over it both ways.
    CHECK(s.press(0, PAD_X) == only(0, Event::Preview) && s.wears(0, "alpha", 2));
    CHECK(s.press(0, PAD_Y) == only(0, Event::Preview) && s.wears(0, "alpha", 0));
    CHECK(s.press(1, PAD_Y) == only(1, Event::Preview) && s.wears(1, "alpha", 9));
    CHECK(!s.select.choose(0, "alpha", "c9") && s.wears(0, "alpha", 0));
    // Both reach for c5 in the same frame. Player one goes first.
    CHECK(s.select.choose(0, "alpha", "c4") && s.select.choose(1, "alpha", "c6"));
    CHECK(s.tap(PAD_X, PAD_Y) == previews && s.wears(0, "alpha", 5) && s.wears(1, "alpha", 4));
    CHECK(s.tap(PAD_A, PAD_A) == confirms && s.wears(0, "alpha", 5) && s.wears(1, "alpha", 4));

    // An empty port holds nothing back. When it returns it steps aside, unless it had confirmed.
    Screen t;
    t.held.player[1] = {};
    CHECK(t.frame() == nothing && !t.view(1).plugged && t.wears(1, "alpha", 1));
    CHECK(t.press(0, PAD_X) == only(0, Event::Preview) && t.wears(0, "alpha", 1));
    t.held.player[1].kind = PadKind::Pro;
    CHECK(t.frame() == only(1, Event::Preview) && t.view(1).plugged && t.wears(1, "alpha", 2));
    CHECK(t.press(1, PAD_A) == only(1, Event::Confirm));
    t.held.player[1] = {};
    CHECK(t.frame() == nothing && t.view(1).confirmed);
    CHECK(t.press(0, PAD_X) == only(0, Event::Preview) && t.wears(0, "alpha", 3));
    t.held.player[1].kind = PadKind::Pro;
    CHECK(t.frame() == nothing && t.view(1).confirmed && t.wears(1, "alpha", 2));
}

void tag_restoration() {
    for (int me : {0, 1}) {
        Screen s;
        s.catalog.tags = {{{"AAA", "alpha"}, "c6"}, {{"AAA", "beta"}, "c8"}, {{"BBB", "alpha"}, "c6"}};
        CHECK(s.select.set_tag(me, "AAA") && s.wears(me, "alpha", 6) && s.view(me).tag == "AAA");
        CHECK(s.press(me, PAD_RIGHT) == only(me, Event::Preview) && s.wears(me, "beta", 8));
        CHECK(s.press(me, PAD_LEFT) == only(me, Event::Preview) && s.wears(me, "alpha", 6));
        // The same tag cannot be on both ports. Another one that wants a taken outfit keeps what it has.
        const int other = 1 - me;
        const auto before = s.view(other);
        CHECK(!s.select.set_tag(other, "AAA") && s.view(other) == before);
        CHECK(s.select.set_tag(other, "BBB") && s.wears(other, "alpha", other));
        // Nothing the player did not choose is saved, so BBB still means c6.
        CHECK(s.tap(PAD_A, PAD_A) == confirms && s.catalog.writes == 0);
        CHECK(s.saved("BBB", "alpha") == "c6");
        // A choice is saved once, on confirming, for this tag and fighter alone.
        CHECK(s.press(me, PAD_B) == only(me, Event::Cancel));
        s.press(me, PAD_X);
        CHECK(s.press(me, PAD_X) == only(me, Event::Preview) && s.wears(me, "alpha", 8) && s.catalog.writes == 0);
        CHECK(s.press(me, PAD_A) == only(me, Event::Confirm) && s.catalog.writes == 1);
        CHECK(s.saved("AAA", "alpha") == "c8" && s.saved("AAA", "beta") == "c8" && s.saved("BBB", "alpha") == "c6");
        CHECK(s.press(me, PAD_B) == only(me, Event::Cancel) && s.press(me, PAD_A) == only(me, Event::Confirm) && s.catalog.writes == 1);
        // Changing it while confirmed is another choice.
        CHECK(s.press(me, PAD_Y) == only(me, Event::Confirm) && s.catalog.writes == 2 && s.saved("AAA", "alpha") == "c7");
        // A new session finds it again. A guest neither reads nor saves.
        CHECK(s.select.open(s.catalog) && s.frame() == previews);
        CHECK(s.wears(0, "alpha", 0) && s.wears(1, "alpha", 1) && s.view(me).tag.empty());
        const int reads = s.catalog.reads;
        s.press(me, PAD_X);
        s.press(me, PAD_A);
        s.press(me, PAD_B);
        CHECK(s.catalog.reads == reads && s.catalog.writes == 2);
        CHECK(s.select.set_tag(me, "AAA") && s.wears(me, "alpha", 7));
        // Going back to guest keeps the outfit. Repeating a tag does not undo what is being looked at.
        CHECK(s.press(me, PAD_X) == only(me, Event::Preview) && s.wears(me, "alpha", 8));
        CHECK(s.select.set_tag(me, "AAA") && s.wears(me, "alpha", 8));
        CHECK(s.select.set_tag(me, "") && s.wears(me, "alpha", 8));
        // An outfit that is no longer in the catalog.
        s.catalog.tags[{"CCC", "alpha"}] = "removed";
        CHECK(s.select.set_tag(me, "CCC") && s.wears(me, "alpha", 8));
        // A guest who confirms and then picks a tag stays confirmed. A new tag takes the choice, another brings its own.
        CHECK(s.select.set_tag(me, "") && s.press(me, PAD_X) == only(me, Event::Preview) && s.press(me, PAD_A) == only(me, Event::Confirm));
        CHECK(s.catalog.writes == 2 && s.select.set_tag(me, "DDD") && s.view(me).confirmed && s.wears(me, "alpha", 9));
        CHECK(s.catalog.writes == 3 && s.saved("DDD", "alpha") == "c9");
        CHECK(s.select.set_tag(me, "AAA") && s.view(me).confirmed && s.wears(me, "alpha", 7) && s.catalog.writes == 3);
    }
}

void mirror_tag_swap() {
    for (bool team : {false, true}) {
        Screen s;
        s.catalog.tags = {{{"AAA", "alpha"}, "c1"}, {{"BBB", "alpha"}, "c0"}};
        CHECK(s.select.set_tag(1, "BBB"));
        if (team) CHECK(s.select.set_team(1, Team::Red));
        else CHECK(s.select.choose(1, "alpha", "c1"));
        // A team color or manual preview takes precedence over restoring both tags.
        CHECK(s.select.set_tag(0, "AAA"));
        CHECK(s.wears(0, "alpha", 0) && s.wears(1, "alpha", 1) && s.catalog.writes == 0);
    }
    Screen s;
    s.catalog.tags = {{{"AAA", "alpha"}, "c1"}, {{"BBB", "alpha"}, "c0"}};
    CHECK(s.select.set_tag(1, "BBB") && s.tap(PAD_A, PAD_A) == confirms);
    CHECK(s.select.set_tag(0, "AAA") && s.view(0).confirmed && s.view(1).confirmed);
    CHECK(s.wears(0, "alpha", 1) && s.wears(1, "alpha", 0));
    // Back must still restore the peer's new confirmed outfit after another preview.
    CHECK(s.press(1, PAD_B) == only(1, Event::Cancel));
    CHECK(s.press(1, PAD_X) == only(1, Event::Preview));
    CHECK(s.press(1, PAD_B) == only(1, Event::Back));
    CHECK(s.wears(1, "alpha", 0) && s.catalog.writes == 0);

    // A confirmed guest pick must not overwrite a returning tag's blocked preference.
    Screen guest;
    guest.catalog.tags = {{{"AAA", "alpha"}, "c1"}};
    CHECK(guest.press(0, PAD_X) == only(0, Event::Preview) && guest.wears(0, "alpha", 2));
    CHECK(guest.press(0, PAD_A) == only(0, Event::Confirm));
    CHECK(guest.select.set_tag(0, "AAA") && guest.wears(0, "alpha", 2));
    CHECK(guest.catalog.writes == 0 && guest.saved("AAA", "alpha") == "c1");
}

void missing_files() {
    for (int me : {0, 1}) {
        Screen s(false);
        auto& alpha = s.catalog.list[0].outfits;
        alpha[2].portrait = alpha[5].stock = alpha[6].costume = "";
        s.catalog.tags[{"AAA", "alpha"}] = "c5";
        CHECK(s.select.open(s.catalog) && s.frame() == previews);
        CHECK(s.press(1 - me, PAD_RIGHT) == only(1 - me, Event::Preview));
        CHECK(s.select.choose(me, "alpha", "c0"));
        for (int slot : {1, 3, 4, 7, 8, 9, 0, 1}) CHECK(s.press(me, PAD_X) == only(me, Event::Preview) && s.wears(me, "alpha", slot));
        for (int slot : {0, 9, 8, 7, 4, 3, 1}) CHECK(s.press(me, PAD_Y) == only(me, Event::Preview) && s.wears(me, "alpha", slot));
        for (const char* id : {"c2", "c5", "c6"}) CHECK(!s.select.choose(me, "alpha", id) && s.wears(me, "alpha", 1));
        CHECK(s.select.set_tag(me, "AAA") && s.wears(me, "alpha", 1));
    }
    // A fighter with nothing complete is passed over, also as the first one.
    Screen s(false);
    for (auto& o : s.catalog.list[0].outfits) o.stock = "";
    CHECK(s.select.open(s.catalog) && s.frame() == previews && s.wears(0, "beta", 0) && s.wears(1, "beta", 1));
    CHECK(s.press(0, PAD_X) == only(0, Event::Preview) && s.press(0, PAD_RIGHT) == nothing && s.wears(0, "beta", 2));
    CHECK(!s.select.choose(0, "alpha") && s.wears(0, "beta", 2));
    // With a single complete outfit both players share it rather than lose the fighter.
    Screen t(false);
    for (auto& f : t.catalog.list) for (auto& o : f.outfits) if (o.id != "c7") o.portrait = "";
    CHECK(t.select.open(t.catalog) && t.frame() == previews && t.wears(0, "alpha", 7) && t.wears(1, "alpha", 7));
    CHECK(t.tap(PAD_X, PAD_L) == nothing && t.tap(PAD_A, PAD_A) == confirms);
}

void cancel_and_back() {
    for (int me : {0, 1}) {
        Screen s;
        CHECK(s.select.choose(me, "beta", "c3"));
        // Nothing confirmed yet, so leaving keeps what is shown.
        CHECK(s.press(me, PAD_B) == only(me, Event::Back) && s.wears(me, "beta", 3));
        CHECK(s.press(me, PAD_A) == only(me, Event::Confirm) && s.view(me).confirmed);
        CHECK(s.press(me, PAD_A) == nothing && s.press(me, PAD_LEFT) == nothing && s.wears(me, "beta", 3));
        CHECK(s.press(me, PAD_B) == only(me, Event::Cancel) && !s.view(me).confirmed && s.wears(me, "beta", 3));
        // Looking around and leaving returns to the last confirmed pick.
        s.press(me, PAD_RIGHT);
        s.press(me, PAD_X);
        CHECK(s.view(me).focus == "alpha");
        CHECK(s.press(me, PAD_B) == only(me, Event::Back) && s.wears(me, "beta", 3) && !s.view(me).confirmed);
        // Changing outfit after confirming confirms the new one, and that is what a later cancel keeps.
        s.press(me, PAD_A);
        CHECK(s.press(me, PAD_X) == only(me, Event::Confirm) && s.view(me).confirmed && s.wears(me, "beta", 4));
        s.press(me, PAD_B);
        s.press(me, PAD_Y);
        CHECK(s.wears(me, "beta", 3) && s.press(me, PAD_B) == only(me, Event::Back) && s.wears(me, "beta", 4));
        // The other player took it in the meantime.
        s.press(me, PAD_X);
        CHECK(s.select.choose(1 - me, "beta", "c4"));
        CHECK(s.press(me, PAD_B) == only(me, Event::Back) && s.wears(me, "beta", 5) && s.wears(1 - me, "beta", 4));
    }
}

void shoulder_jumps() {
    Screen s;
    s.press(1, PAD_RIGHT);
    const char* on[] = {"alpha", "beta"};
    for (int me : {0, 1}) {
        // A quarter of ten outfits is two.
        for (int slot : {2, 4, 6, 8, 0, 2}) CHECK(s.press(me, PAD_R) == only(me, Event::Preview) && s.wears(me, on[me], slot));
        for (int slot : {0, 8, 6}) CHECK(s.press(me, PAD_L) == only(me, Event::Preview) && s.wears(me, on[me], slot));
        CHECK(s.press(me, PAD_X) == only(me, Event::Preview) && s.press(me, PAD_R) == only(me, Event::Preview) && s.wears(me, on[me], 9));
        CHECK(s.press(me, PAD_R) == only(me, Event::Preview) && s.wears(me, on[me], 1));
        CHECK(s.press(me, PAD_A) == only(me, Event::Confirm) && s.press(me, PAD_L) == only(me, Event::Confirm) && s.wears(me, on[me], 9));
    }
    // In a mirror match the jump counts only what is free, and never lands on the other player.
    CHECK(s.press(1, PAD_B) == only(1, Event::Cancel) && s.select.choose(1, "alpha", "c7"));
    CHECK(s.press(1, PAD_R) == only(1, Event::Preview) && s.wears(1, "alpha", 0));
    // Fewer than four outfits still move by one.
    Screen t(false);
    t.catalog.list[0].outfits.resize(3);
    CHECK(t.select.open(t.catalog) && t.frame() == previews && t.press(1, PAD_RIGHT) == only(1, Event::Preview));
    CHECK(t.press(0, PAD_R) == only(0, Event::Preview) && t.wears(0, "alpha", 1));
}

void teams_and_glow() {
    // A mirror match, red against blue. Red has c1, c4 and c7. Blue has c2 and c5.
    Screen s;
    s.catalog.tags = {{{"AAA", "alpha"}, "c8"}, {{"BBB", "alpha"}, "c5"}};
    CHECK(s.select.set_tag(0, "AAA") && s.select.set_tag(1, "BBB") && s.wears(0, "alpha", 8) && s.wears(1, "alpha", 5));
    // The color overrides a tag's outfit that does not match it, and leaves one that does.
    CHECK(s.select.set_team(0, Team::Red) && s.select.set_team(1, Team::Blue));
    CHECK(s.wears(0, "alpha", 1) && s.wears(1, "alpha", 5));
    CHECK(s.view(0).team == Team::Red && !s.view(0).glow && s.view(1).team == Team::Blue && !s.view(1).glow);
    for (int slot : {4, 7, 1, 4}) CHECK(s.press(0, PAD_X) == only(0, Event::Preview) && s.wears(0, "alpha", slot));
    for (int slot : {2, 5, 2}) CHECK(s.press(1, PAD_Y) == only(1, Event::Preview) && s.wears(1, "alpha", slot));
    CHECK(!s.select.choose(0, "alpha", "c2") && s.wears(0, "alpha", 4));
    // What the team left them with is not saved. After the team match the tag's own outfit is back.
    // The rules can change after both have confirmed, and they stay confirmed.
    CHECK(s.tap(PAD_A, PAD_A) == confirms && s.catalog.writes == 0);
    CHECK(s.select.set_team(0, Team::None) && s.select.set_team(1, Team::None));
    CHECK(s.wears(0, "alpha", 8) && s.wears(1, "alpha", 5) && s.view(0).confirmed && s.view(1).confirmed);
    CHECK(s.select.set_team(0, Team::Blue) && s.wears(0, "alpha", 2) && s.view(0).confirmed);
    CHECK(s.select.set_team(0, Team::None) && s.wears(0, "alpha", 8) && s.view(0).confirmed);
    CHECK(s.tap(PAD_B, PAD_B) == Events{Event::Cancel, Event::Cancel} && s.catalog.writes == 0);
    // Nor does a new tag take over a color picked for the team.
    CHECK(s.select.set_tag(0, "NEW") && s.select.set_team(0, Team::Red) && s.press(0, PAD_X) == only(0, Event::Preview));
    CHECK(s.press(0, PAD_A) == only(0, Event::Confirm) && s.select.set_team(0, Team::None));
    CHECK(s.saved("NEW", "alpha").empty() && s.catalog.writes == 0);
    CHECK(s.press(0, PAD_B) == only(0, Event::Cancel) && s.select.set_tag(0, "AAA") && s.wears(0, "alpha", 8));

    // With glow every outfit fits, the tag's own included, and the glow carries the team.
    CHECK(s.select.set_team(0, Team::Red, true) && s.select.set_team(1, Team::Blue, true));
    CHECK(s.wears(0, "alpha", 8) && s.view(0).glow && s.view(0).team == Team::Red);
    CHECK(s.wears(1, "alpha", 5) && s.view(1).glow && s.view(1).team == Team::Blue);
    CHECK(s.press(0, PAD_X) == only(0, Event::Preview) && s.wears(0, "alpha", 9));
    // Repeating the setting does not undo that. Both can wear the same thing, as the glow tells them apart.
    CHECK(s.select.set_team(0, Team::Red, true) && s.wears(0, "alpha", 9));
    CHECK(s.select.choose(1, "alpha", "c9") && s.wears(1, "alpha", 9));
    CHECK(s.tap(PAD_A, PAD_A) == confirms && s.saved("AAA", "alpha") == "c9" && s.saved("BBB", "alpha") == "c9");
    // Back in a free-for-all the first to leave the team steps aside.
    s.tap(PAD_B, PAD_B);
    CHECK(s.select.set_team(1, Team::None) && s.wears(1, "alpha", 0) && s.select.set_team(0, Team::None) && s.wears(0, "alpha", 9));
    CHECK(!s.view(0).glow && s.select.set_team(0, Team::None, true) && !s.view(0).glow);

    // No outfit in that color: refused without glow, and passed over by the cursor.
    Screen t(false);
    for (auto& o : t.catalog.list[1].outfits) o.color = Team::None;
    CHECK(t.select.open(t.catalog) && t.frame() == previews && t.press(0, PAD_RIGHT) == only(0, Event::Preview));
    const auto before = t.view(0);
    CHECK(!t.select.set_team(0, Team::Green) && t.view(0) == before);
    CHECK(t.select.set_team(0, Team::Green, true) && t.wears(0, "beta", 0));
    CHECK(t.select.set_team(1, Team::Green) && t.wears(1, "alpha", 3) && t.press(1, PAD_RIGHT) == nothing);
}

void invalid_input() {
    Screen s;
    CHECK(s.select.choose(0, "beta", "c4") && s.press(0, PAD_A) == only(0, Event::Confirm));
    CHECK(s.select.choose(1, "alpha", "c7") && s.select.set_tag(1, "AAA"));
    const View kept[] = {s.view(0), s.view(1)};
    const auto intact = [&] { return s.view(0) == kept[0] && s.view(1) == kept[1]; };

    // Unknown IDs and ports, and a cursor that passes over other fighters after confirming.
    for (const char* id : {"", "gamma", "ALPHA", "c1"}) CHECK(!s.select.choose(1, id) && !s.select.choose(1, id, "c1") && intact());
    for (const char* id : {"c10", "C1", "c", "alpha", "alpha-c1-stock"}) CHECK(!s.select.choose(1, "alpha", id) && intact());
    for (int port : {-1, 2, std::numeric_limits<int>::max(), std::numeric_limits<int>::min()}) {
        CHECK(!s.select.choose(port, "alpha") && !s.select.set_tag(port, "BBB") && !s.select.set_team(port, Team::Red));
        CHECK(s.view(port) == View{} && intact());
    }
    CHECK(!s.select.choose(0, "alpha") && !s.select.choose(0, "beta", "c5") && !s.select.set_tag(0, "AAA") && intact());
    CHECK(!s.select.set_team(1, Team(4)) && !s.select.set_team(1, Team(-1), true) && intact());

    // Pads: broken sticks, opposite or simultaneous buttons, every button, unknown buttons and an unknown kind.
    const float broken[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                            -std::numeric_limits<float>::infinity(), 1.5f, -200.f};
    for (float x : broken) {
        s.held.player[1].left_x = x;
        CHECK(s.frame() == nothing && intact());
    }
    s.held.player[1].left_x = 0;
    for (uint32_t buttons : {PAD_LEFT | PAD_RIGHT, PAD_X | PAD_Y, PAD_L | PAD_R, PAD_A | PAD_B, PAD_A | PAD_X, ~0u, ~0u << 17,
                             uint32_t(PAD_PLUS), uint32_t(PAD_ZR), uint32_t(PAD_UP)}) CHECK(s.press(1, buttons) == nothing && intact());
    s.held.player[1].kind = PadKind(9);
    CHECK(s.press(1, PAD_X) == nothing && !s.view(1).plugged && s.view(1).preview == kept[1].preview);
    s.held.player[1].kind = PadKind::Pro;
    CHECK(s.frame() == only(1, Event::Preview) && intact());
    MenuInput empty;
    empty.pressed[0] = MENU_CANCEL;
    CHECK(s.select.tick(empty) == nothing && s.view(0).confirmed && s.view(0).preview == kept[0].preview);
    CHECK(s.frame() == only(1, Event::Preview) && intact());

    // A bad catalog or profile leaves the open screen as it was.
    synthetic::Catalog bad;
    const auto good = bad.list;
    const auto refused = [&](auto edit) {
        bad.list = good;
        edit(bad.list);
        return !s.select.open(bad) && intact();
    };
    CHECK(refused([](auto& f) { f.clear(); }));
    CHECK(refused([](auto& f) { f[1].id = "alpha"; }));
    CHECK(refused([](auto& f) { f[1].id = ""; }));
    CHECK(refused([](auto& f) { f[1].outfits[9].id = "c0"; }));
    CHECK(refused([](auto& f) { f[0].outfits[3].id = ""; }));
    CHECK(refused([](auto& f) { for (auto& x : f) x.outfits.clear(); }));
    CHECK(refused([](auto& f) { for (auto& x : f) for (auto& o : x.outfits) o.portrait = ""; }));
    CHECK(!s.select.open(bad, Profile(2)) && intact());
    CHECK(s.press(1, PAD_X) == only(1, Event::Preview) && s.wears(1, "alpha", 8));
}

void held_buttons_and_stick() {
    // The button that opened the screen is still down.
    Screen s(false);
    CHECK(s.select.open(s.catalog));
    s.held.player[0].buttons = s.held.player[1].buttons = PAD_A;
    CHECK(s.frame() == previews);
    for (int i = 0; i < 5; ++i) CHECK(s.frame() == nothing);
    CHECK(!s.view(0).confirmed && !s.view(1).confirmed);
    s.held.player[0].buttons = s.held.player[1].buttons = 0;
    CHECK(s.frame() == nothing && s.tap(PAD_A, PAD_A) == confirms && s.tap(PAD_B, PAD_B) == Events{Event::Cancel, Event::Cancel});
    for (int me : {0, 1}) {
        auto& pad = s.held.player[me];
        // Holding never repeats. A second button counts while the first stays down.
        pad.buttons = PAD_X;
        CHECK(s.frame() == only(me, Event::Preview));
        for (int i = 0; i < 90; ++i) CHECK(s.frame() == nothing);
        pad.buttons |= PAD_R;
        CHECK(s.frame() == only(me, Event::Preview) && s.frame() == nothing);
        pad.buttons = 0;
        CHECK(s.frame() == nothing);
        // Plugging in, or swapping the controller, with a button held.
        const auto kind = pad.kind;
        const auto before = s.view(me);
        pad = {};
        CHECK(s.frame() == nothing && !s.view(me).plugged);
        pad = {kind, PAD_X};
        CHECK(s.frame() == only(me, Event::Preview) && s.frame() == nothing && s.view(me) == before);
        pad = {PadKind::GamePad, PAD_X};
        CHECK(s.frame() == nothing && s.frame() == nothing && s.view(me) == before);
        pad = {kind};
        CHECK(s.frame() == nothing);
        // One move per push, although the stick trembles on the way.
        const auto from = before.focus;
        for (float x : {.2f, .59f}) { pad.left_x = x; CHECK(s.frame() == nothing); }
        pad.left_x = .6f;
        CHECK(s.frame() == only(me, Event::Preview) && s.view(me).focus != from);
        for (float x : {.55f, .62f, .31f, .7f, 1.f}) { pad.left_x = x; CHECK(s.frame() == nothing); }
        pad.left_x = .1f;
        CHECK(s.frame() == nothing);
        pad.left_x = -1.f;
        CHECK(s.frame() == only(me, Event::Preview) && s.view(me).focus == from);
        pad.left_x = 0;
        CHECK(s.frame() == nothing);
    }
}

// Any input at all: random pads, pulled plugs, broken sticks and requests by ID that are often wrong.
struct Player {
    std::mt19937 random;
    explicit Player(unsigned seed) : random(seed) {}
    int below(int n) { return int(random() % unsigned(n)); }
    void pads(driver::Pads& held) {
        static constexpr uint32_t buttons[] = {0, 0, PAD_X, PAD_Y, PAD_R, PAD_L, PAD_A, PAD_B, PAD_LEFT, PAD_RIGHT, PAD_X | PAD_A, ~0u};
        static constexpr float sticks[] = {0, 0, 0, 0, .5f, .7f, -.7f, std::numeric_limits<float>::quiet_NaN()};
        for (int port = 0; port < PORTS; ++port) {
            const auto kind = below(60) ? port ? PadKind::Pro : PadKind::GameCube : PadKind::None;
            held.player[port] = {kind, buttons[below(12)], sticks[below(8)]};
        }
    }
    bool request(OutfitSelect& s) {
        static const std::string fighters[] = {"alpha", "beta", "gamma"}, tags[] = {"", "AAA", "BBB"};
        // Drawn one by one. Compilers evaluate the arguments of a call in different orders.
        const int what = below(12), port = below(4) - 1, name = below(3), slot = below(12), team = below(5), glow = below(2);
        switch (what) {
        case 0: return s.choose(port, fighters[name], "c" + std::to_string(slot));
        case 1: return s.choose(port, fighters[name]);
        case 2: return s.set_tag(port, tags[name]);
        case 3: return s.set_team(port, Team(team), glow);
        }
        return false;
    }
};
// How many outfits a port could wear of the fighter it shows, the other player aside.
int wardrobe(const synthetic::Catalog& catalog, const View& v) {
    int count = 0;
    for (const auto& f : catalog.list) if (f.id == v.focus) for (const auto& o : f.outfits)
        count += o.complete() && (v.team == Team::None || v.glow || o.color == v.team);
    return count;
}
void random_play() {
    unsigned teammates = 0, last_one = 0, glowing = 0, confirmed = 0;
    for (unsigned seed = 0; seed < 8; ++seed) {
        Screen s(false), again(false);
        for (auto* screen : {&s, &again}) {
            screen->catalog.list[0].outfits[3].portrait = screen->catalog.list[1].outfits[6].stock = "";
            CHECK(screen->select.open(screen->catalog));
        }
        Player one(seed), two(seed);
        bool whole = true, distinct = true, still = true, same = true;
        for (int n = 0; n < 4000; ++n) {
            same &= one.request(s.select) == two.request(again.select);
            const View before[] = {s.view(0), s.view(1)};
            one.pads(s.held);
            two.pads(again.held);
            const auto events = s.frame();
            same &= events == again.frame();
            const View v[] = {s.view(0), s.view(1)};
            for (int port = 0; port < PORTS; ++port) {
                // Always one complete slot, in the team's color unless it glows.
                bool found = false;
                for (const auto& f : s.catalog.list) for (const auto& o : f.outfits) found |= f.id == v[port].focus && o == v[port].preview;
                whole &= found && v[port].preview.complete() &&
                         (v[port].team == Team::None || v[port].glow || v[port].preview.color == v[port].team);
                // Without an event of its own nothing but the plug changes.
                auto was = before[port];
                was.plugged = v[port].plugged;
                still &= events[port] != Event::None || was == v[port];
                same &= v[port] == again.view(port);
                glowing += v[port].glow;
                confirmed += v[port].confirmed;
            }
            // The same outfit on both only in a team battle, or when one of them has no other.
            if (v[0].focus == v[1].focus && v[0].preview == v[1].preview &&
                (v[0].plugged || v[0].confirmed) && (v[1].plugged || v[1].confirmed)) {
                const bool teams = v[0].team != Team::None && v[1].team != Team::None;
                const bool forced = wardrobe(s.catalog, v[0]) == 1 || wardrobe(s.catalog, v[1]) == 1;
                distinct &= teams || forced;
                teammates += teams;
                last_one += !teams;
            }
        }
        CHECK(whole);
        CHECK(distinct);
        CHECK(still);
        CHECK(same && s.catalog.tags == again.catalog.tags);
        for (const auto& [key, outfit] : s.catalog.tags) CHECK(!(key.second == "alpha" && outfit == "c3") && !(key.second == "beta" && outfit == "c6"));
        CHECK(s.catalog.writes > 0);
    }
    CHECK(teammates && last_one && glowing && confirmed);    // the script did reach these states
}

void vanilla_bypass() {
    // The same frames and requests in both profiles.
    const auto play = [](Screen& s) {
        Player player(4);
        unsigned acted = 0;
        for (int n = 0; n < 2000; ++n) {
            acted += player.request(s.select);
            player.pads(s.held);
            acted += s.frame() != nothing;
        }
        return acted;
    };
    Screen legacy(false), vanilla(false);
    CHECK(legacy.select.open(legacy.catalog, Profile::Legacy) && vanilla.select.open(vanilla.catalog, Profile::Vanilla));
    CHECK(play(legacy) > 0 && legacy.catalog.reads > 0 && legacy.catalog.writes > 0);
    CHECK(play(vanilla) == 0 && vanilla.catalog.reads == 0 && vanilla.catalog.writes == 0);
    CHECK(vanilla.view(0) == View{} && vanilla.view(1) == View{});
    // Nothing of a Legacy session is left after changing profile, and Legacy is the default.
    const int reads = legacy.catalog.reads, writes = legacy.catalog.writes;
    CHECK(legacy.select.open(legacy.catalog, Profile::Vanilla) && legacy.view(0) == View{} && legacy.view(1) == View{});
    CHECK(play(legacy) == 0 && legacy.catalog.reads == reads && legacy.catalog.writes == writes);
    CHECK(legacy.select.open(legacy.catalog) && legacy.catalog.reads == reads + 1 && legacy.wears(0, "alpha", 0));
    // A screen that was never opened does nothing either.
    Screen closed(false);
    CHECK(play(closed) == 0 && closed.catalog.reads == 0 && closed.catalog.writes == 0 && closed.view(0) == View{});
}
} // namespace

int main() {
    return run_cases("outfit", {
        {"simultaneous mirror picks", mirror_picks}, {"independent cycling", independent_cycling},
        {"wraparound", wraparound}, {"duplicate picks", duplicate_picks}, {"tag restoration", tag_restoration},
        {"mirror tag swap", mirror_tag_swap},
        {"missing files", missing_files}, {"cancel and back", cancel_and_back}, {"shoulder jumps", shoulder_jumps},
        {"teams and glow", teams_and_glow}, {"invalid input", invalid_input}, {"held buttons and stick", held_buttons_and_stick},
        {"random play", random_play}, {"Vanilla bypass", vanilla_bypass}});
}
