// SPDX-License-Identifier: GPL-3.0-or-later
// Two controllers on the stage screen, from pads to the pick that gets loaded. Every stage and number is made up.
#include "../../game/presentation/stages.h"
#include "cases.h"
#include "synthetic.h"
#include <bit>
#include <set>

using namespace presentation;
using namespace os;
namespace {
Field value(const char* name, float v) { return {name, std::bit_cast<uint32_t>(v)}; }
Geometry ground(float half) {
    return {{value("floor left x", -half), value("floor left y", 0), value("floor right x", half), value("floor right y", 0),
             {"floor kind", 1}, value("platform left x", -20), value("platform right x", 20), value("platform y", 30), {"platform kind", 2}},
            {value("left x", -half), value("left y", 0), value("right x", half), value("right y", 0)},
            {value("1 x", -40), value("1 y", 0), value("1 facing", 1), value("2 x", 40), value("2 y", 0), value("2 facing", -1)},
            {value("left", -160), value("right", 160), value("top", 120), value("bottom", -60), value("tilt", .1f)},
            {value("left", -220), value("right", 220), value("top", 190), value("bottom", -110)}};
}
std::string picture(const std::string& stage, const std::string& variant) { return stage + "-" + variant + "-preview"; }

// In the menu: arena with legal, alt1 and alt2, harbor with legal and alt1, and tower with legal alone.
struct Stages final : StageCatalog {
    std::vector<Stage> list;
    int reads = 0;

    static Alternate alternate(const std::string& stage, const std::string& id, float half, Offer offer = Offer::Enabled) {
        return {id, picture(stage, id), ground(half), offer};
    }
    Stages() {
        const auto add = [&](const std::string& id, float half, Offer offer, std::vector<Alternate> alternates) {
            list.push_back({id, picture(id, "legal"), ground(half), std::move(alternates), offer});
        };
        add("arena", 70, Offer::Enabled, {alternate("arena", "alt1", 70), alternate("arena", "secret", 70, Offer::Hidden),
                                          alternate("arena", "alt2", 70), alternate("arena", "old", 70, Offer::Disabled)});
        add("cellar", 60, Offer::Hidden, {alternate("cellar", "alt1", 60)});
        add("harbor", 80, Offer::Enabled, {alternate("harbor", "alt1", 80)});
        add("attic", 50, Offer::Disabled, {});
        add("tower", 65, Offer::Enabled, {});
    }
    std::vector<Stage> stages() override { ++reads; return list; }
};

struct Screen {
    Stages catalog;
    MenuPads pads;
    StageSelect select;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};

    explicit Screen(Alternates alternates = Alternates::On, uint32_t seed = 1) {
        CHECK(select.open(catalog, alternates, seed));
        CHECK(frame() == Event::None);
    }
    Event frame() { return select.tick(pads.read(held)); }
    Event tap(uint32_t one, uint32_t two) {
        held.player[0].buttons = one;
        held.player[1].buttons = two;
        const auto event = frame();
        held.player[0].buttons = held.player[1].buttons = 0;
        CHECK(frame() == Event::None);
        return event;
    }
    Event press(int port, uint32_t button) { return port ? tap(0, button) : tap(button, 0); }
    // The stage and look under the cursor, with the picture of that one look.
    bool shows(const std::string& stage, const std::string& variant) const {
        return select.view() == StagePick{stage, variant, picture(stage, variant)};
    }
    bool on_random() const { return select.view() == StagePick{}; }
    bool picked(const std::string& stage, const std::string& variant) const {
        return select.pick() == StagePick{stage, variant, picture(stage, variant)};
    }
};

void previews() {
    for (int me : {0, 1}) {
        Screen s;
        CHECK(s.shows("arena", "legal"));
        // Around the stages and the random entry, both ways.
        for (int lap = 0; lap < 2; ++lap) {
            for (const char* stage : {"harbor", "tower"}) CHECK(s.press(me, PAD_RIGHT) == Event::Preview && s.shows(stage, "legal"));
            CHECK(s.press(me, PAD_RIGHT) == Event::Preview && s.on_random());
            CHECK(s.press(me, PAD_RIGHT) == Event::Preview && s.shows("arena", "legal"));
        }
        CHECK(s.press(me, PAD_LEFT) == Event::Preview && s.on_random());
        for (const char* stage : {"tower", "harbor", "arena"}) CHECK(s.press(me, PAD_LEFT) == Event::Preview && s.shows(stage, "legal"));
        // Around the looks of one stage, both ways. Another stage starts at its legal one.
        for (const char* look : {"alt1", "alt2", "legal", "alt1"}) CHECK(s.press(me, PAD_X) == Event::Preview && s.shows("arena", look));
        for (const char* look : {"legal", "alt2", "alt1"}) CHECK(s.press(me, PAD_Y) == Event::Preview && s.shows("arena", look));
        CHECK(s.press(me, PAD_RIGHT) == Event::Preview && s.shows("harbor", "legal"));
        CHECK(s.press(me, PAD_LEFT) == Event::Preview && s.shows("arena", "legal"));
        // A look without a picture is left out, and so is a stage.
        s.catalog.list[0].alternates[0].preview = s.catalog.list[2].preview = "";
        CHECK(s.select.open(s.catalog, Alternates::On, 1));
        CHECK(s.press(me, PAD_X) == Event::Preview && s.shows("arena", "alt2") && !s.select.choose("arena", "alt1") && !s.select.choose("harbor"));
        CHECK(s.press(me, PAD_RIGHT) == Event::Preview && s.shows("tower", "legal"));
        CHECK(s.select.refused() == std::vector<std::string>{"arena/alt1: no preview", "harbor: no preview"});
    }
}

void enabled_random_and_off() {
    Screen on, off(Alternates::Off), random(Alternates::Random);
    CHECK(on.press(0, PAD_X) == Event::Preview && on.press(1, PAD_A) == Event::Confirm && on.picked("arena", "alt1"));
    // A random stage comes with its legal look, whatever is on show.
    for (int i = 0; i < 30; ++i) CHECK(on.shows("arena", "alt1") && on.press(i % 2, PAD_PLUS) == Event::Confirm && on.select.pick().variant == "legal");
    // Off leaves the legal look only.
    for (uint32_t button : {PAD_X, PAD_Y}) CHECK(off.press(0, button) == Event::None && off.shows("arena", "legal"));
    CHECK(!off.select.choose("arena", "alt1") && !off.select.choose("arena", "secret") && off.select.choose("arena", "legal"));
    CHECK(off.press(1, PAD_A) == Event::Confirm && off.picked("arena", "legal"));
    // Random shows the stage, leaves the look open and picks one on confirming.
    CHECK(random.select.view() == StagePick{"arena", "", "arena-legal-preview"} && random.press(0, PAD_X) == Event::None);
    for (const char* look : {"legal", "alt1", "secret"}) CHECK(!random.select.choose("arena", look));
    std::set<std::string> looks;
    for (int i = 0; i < 200; ++i) {
        CHECK(random.press(i % 2, PAD_A) == Event::Confirm);
        const auto& pick = random.select.pick();
        CHECK(pick.stage == "arena" && pick.preview == picture("arena", pick.variant));
        looks.insert(pick.variant);
    }
    CHECK(looks == std::set<std::string>{"legal", "alt1", "alt2"});
}

void hidden_and_disabled() {
    Screen s;
    // By ID only. From there the cursor goes on to what is in the menu.
    CHECK(s.select.choose("arena", "secret") && s.shows("arena", "secret"));
    CHECK(s.press(0, PAD_A) == Event::Confirm && s.picked("arena", "secret"));
    CHECK(s.press(0, PAD_X) == Event::Preview && s.shows("arena", "alt2") && s.press(0, PAD_Y) == Event::Preview && s.shows("arena", "alt1"));
    CHECK(s.select.choose("cellar") && s.shows("cellar", "legal") && s.press(1, PAD_X) == Event::Preview && s.shows("cellar", "alt1"));
    CHECK(s.press(1, PAD_RIGHT) == Event::Preview && s.shows("harbor", "legal") && s.press(1, PAD_LEFT) == Event::Preview && s.shows("arena", "legal"));
    CHECK(!s.select.choose("attic") && !s.select.choose("attic", "legal") && !s.select.choose("arena", "old") && s.shows("arena", "legal"));
    CHECK(s.select.refused().empty());        // left out on purpose, not for a fault
    // Nothing in the menu, although two could be asked for.
    for (auto& stage : s.catalog.list) if (stage.offer == Offer::Enabled) stage.offer = Offer::Hidden;
    CHECK(!s.select.open(s.catalog, Alternates::On, 1) && s.shows("arena", "legal"));
}

void seeded_random() {
    // Two machines with the same seed and presses always agree. Hidden and disabled ones never come up.
    std::map<std::string, int> counts[2];
    std::set<std::vector<std::string>> sequences;
    for (uint32_t seed = 0; seed < 20; ++seed) for (auto mode : {Alternates::On, Alternates::Random}) {
        Screen here(mode, seed), there(mode, seed);
        auto& list = there.catalog.list;
        std::reverse(list.begin(), list.end());
        for (auto& entry : list) std::reverse(entry.alternates.begin(), entry.alternates.end());
        CHECK(there.select.open(there.catalog, mode, seed));
        CHECK(there.select.view().stage == "tower" && there.select.offered().front().stage == "tower");
        there.press(1, PAD_LEFT);             // on the random entry, where confirming does the same
        std::vector<std::string> sequence;
        bool same = true, own_picture = true, stays = true;
        for (int n = 0; n < 100; ++n) {
            same &= here.press(n % 2, PAD_PLUS) == Event::Confirm && there.press(0, PAD_A) == Event::Confirm;
            const auto pick = here.select.pick();
            same &= pick == there.select.pick();
            own_picture &= pick.preview == picture(pick.stage, pick.variant);
            stays &= here.select.view().stage == "arena" && there.on_random();
            sequence.push_back(pick.stage + "/" + pick.variant);
            ++counts[mode == Alternates::Random][sequence.back()];
        }
        CHECK(same);
        CHECK(own_picture);
        CHECK(stays);
        CHECK(sequences.insert(sequence).second);
    }
    // 2,000 picks each. Every stage is as likely as another, however many looks it has.
    const auto near = [](int count, int expected) { return count > expected * 8 / 10 && count < expected * 12 / 10; };
    auto& on = counts[0];
    CHECK(on.size() == 3 && near(on["arena/legal"], 667) && near(on["harbor/legal"], 667) && near(on["tower/legal"], 667));
    auto& all = counts[1];
    CHECK(all.size() == 6 && near(all["arena/legal"], 222) && near(all["arena/alt1"], 222) && near(all["arena/alt2"], 222));
    CHECK(near(all["harbor/legal"], 333) && near(all["harbor/alt1"], 333) && near(all["tower/legal"], 667));
}

void alternate_order() {
    Screen a, b;
    auto& looks = b.catalog.list.front().alternates;
    std::reverse(looks.begin(), looks.end());
    CHECK(b.select.open(b.catalog, Alternates::On, 1));
    CHECK(b.press(0, PAD_X) == Event::Preview && b.shows("arena", "alt2"));
    CHECK(a.select.open(a.catalog, Alternates::Random, 7));
    CHECK(b.select.open(b.catalog, Alternates::Random, 7));
    for (int n = 0; n < 40; ++n) {
        CHECK(a.press(0, PAD_A) == Event::Confirm && b.press(0, PAD_A) == Event::Confirm);
        CHECK(a.select.pick() == b.select.pick());
    }
}

void one_changed_value() {
    const Geometry legal = ground(70);
    CHECK(difference(legal, legal).empty() && missing(legal).empty());
    // Every single value of every part, spawns and ledges included, changed in every way an export can differ.
    int fields = 0;
    for (const auto& [part, list] : geometry_parts) for (size_t i = 0; i < (legal.*list).size(); ++i, ++fields) {
        for (int change = 0; change < 6; ++change) {
            Screen s;
            auto& changed = s.catalog.list[0].alternates[0].geometry.*list;
            auto name = changed[i].name;                        // the first one that differs
            if (change == 0) changed[i].bits ^= 1;              // the smallest step
            if (change == 1) changed[i].bits ^= 1u << 31;       // the sign, which also turns 0 into -0
            if (change == 2) changed[i].name += "?";
            if (change == 3) changed.erase(changed.begin() + long(i));
            if (change == 4) {                                  // one more, also after the last one
                name = i + 1 < changed.size() ? changed[i + 1].name : "extra";
                changed.insert(changed.begin() + long(i) + 1, {"extra", 0});
            }
            if (change == 5) {
                if (i) name = changed[i - 1].name;
                std::swap(changed[i], changed[i ? i - 1 : i + 1]);
            }
            const auto why = difference(legal, s.catalog.list[0].alternates[0].geometry);
            CHECK(why == part + std::string(" ") + name);
            // It is left out, said so, and cannot be reached in any way. The others stay.
            CHECK(s.select.open(s.catalog, Alternates::On, 1) && s.select.refused() == std::vector{"arena/alt1: " + why});
            CHECK(!s.select.choose("arena", "alt1") && s.press(0, PAD_X) == Event::Preview && s.shows("arena", "alt2"));
        }
    }
    CHECK(fields == 28);
    Screen s(Alternates::Random);
    s.catalog.list[0].alternates[0].geometry.blast[3].bits ^= 1;
    CHECK(s.select.open(s.catalog, Alternates::Random, 1));
    bool seen = false;
    for (int i = 0; i < 300; ++i) { s.press(0, PAD_A); seen |= s.select.pick().variant == "alt1"; }
    CHECK(!seen);
}

void incomplete_exports() {
    // An empty part would match another empty one. The stage is left out until its own export is whole.
    const std::pair<const char*, void (*)(Geometry&)> gaps[] = {
        {"no collision", [](Geometry& g) { g.collision.clear(); }}, {"no ledges", [](Geometry& g) { g.ledges.clear(); }},
        {"no spawns", [](Geometry& g) { g.spawns.clear(); }}, {"no camera", [](Geometry& g) { g.camera.clear(); }},
        {"no blast", [](Geometry& g) { g.blast.clear(); }}, {"no spawn for every port", [](Geometry& g) { g.spawns.resize(3); }},
        {"not four blast boundaries", [](Geometry& g) { g.blast.pop_back(); }}};
    for (const auto& [why, cut] : gaps) {
        Screen s;
        cut(s.catalog.list[0].geometry);
        for (auto& a : s.catalog.list[0].alternates) cut(a.geometry);
        CHECK(s.select.open(s.catalog, Alternates::On, 1) && s.shows("harbor", "legal"));
        CHECK(s.select.refused() == std::vector{"arena: " + std::string(why)} && !s.select.choose("arena"));
        // Only the alternate's export is short.
        Screen t;
        cut(t.catalog.list[0].alternates[0].geometry);
        CHECK(t.select.open(t.catalog, Alternates::On, 1) && t.select.refused().size() == 1 && !t.select.choose("arena", "alt1"));
        CHECK(t.shows("arena", "legal"));
    }
}

void several_forms() {
    // A real stage that transforms has a blast zone for each form. One boundary short is still refused.
    Screen s;
    for (auto* g : {&s.catalog.list[0].geometry, &s.catalog.list[0].alternates[0].geometry})
        for (const char* side : {"left", "right", "top", "bottom"}) g->blast.push_back(value(side, 300));
    CHECK(s.select.open(s.catalog, Alternates::On, 1));
    CHECK(s.select.choose("arena", "alt1") && s.select.refused() == std::vector<std::string>{"arena/secret: blast left", "arena/alt2: blast left"});
    s.catalog.list[0].alternates[0].geometry.blast[7].bits ^= 1;
    CHECK(s.select.open(s.catalog, Alternates::On, 1) && !s.select.choose("arena", "alt1"));
    s.catalog.list[0].geometry.blast.pop_back();
    CHECK(s.select.open(s.catalog, Alternates::On, 1) && !s.select.choose("arena"));
}

void return_navigation() {
    // Fighter select and stage select share one pad reader, as in the real menus.
    synthetic::Catalog content;
    OutfitSelect outfits;
    Screen s;
    CHECK(outfits.open(content));
    const auto fighters = [&] { return outfits.tick(s.pads.read(s.held)); };
    const auto hold = [&](uint32_t one, uint32_t two) { s.held.player[0].buttons = one; s.held.player[1].buttons = two; };
    CHECK(fighters() == Events{Event::Preview, Event::Preview});
    hold(PAD_A, PAD_A);
    CHECK(fighters() == Events{Event::Confirm, Event::Confirm});
    const View before[] = {outfits.view(0), outfits.view(1)};
    // Stage select opens with A still down on both. It confirms nothing.
    for (int i = 0; i < 5; ++i) CHECK(s.frame() == Event::None);
    hold(0, 0);
    CHECK(s.frame() == Event::None && s.press(1, PAD_RIGHT) == Event::Preview && s.press(0, PAD_X) == Event::Preview && s.shows("harbor", "alt1"));
    hold(0, PAD_B);
    CHECK(s.frame() == Event::Back && s.select.pick() == StagePick{});
    // Back in fighter select B is still down. Both picks are as they were.
    for (int i = 0; i < 5; ++i) CHECK(fighters() == Events{});
    CHECK(outfits.view(0) == before[0] && outfits.view(1) == before[1] && before[0].confirmed && before[1].confirmed);
    hold(0, 0);
    CHECK(fighters() == Events{});
    hold(0, PAD_B);
    CHECK(fighters() == Events{Event::None, Event::Cancel});
    hold(0, 0);
    CHECK(fighters() == Events{});
    hold(0, PAD_A);
    CHECK(fighters() == Events{Event::None, Event::Confirm});
    // And in stage select again the cursor is where it was left.
    CHECK(s.frame() == Event::None && s.shows("harbor", "alt1"));
    hold(0, 0);
    CHECK(s.frame() == Event::None && s.press(0, PAD_A) == Event::Confirm && s.picked("harbor", "alt1"));
}

void both_controllers() {
    Screen s;
    // Together they are one press.
    CHECK(s.tap(PAD_RIGHT, PAD_RIGHT) == Event::Preview && s.shows("harbor", "legal"));
    CHECK(s.tap(PAD_X, PAD_X) == Event::Preview && s.shows("harbor", "alt1"));
    // Different presses in one frame do nothing, so nobody confirms what the other just moved to.
    for (uint32_t other : {PAD_LEFT, PAD_RIGHT, PAD_X, PAD_Y, PAD_B, PAD_PLUS}) {
        CHECK(s.tap(PAD_A, other) == Event::None && s.tap(other, PAD_A) == Event::None);
        CHECK(s.shows("harbor", "alt1") && s.select.pick() == StagePick{});
    }
    // One can hold a direction while the other confirms.
    s.held.player[1].buttons = PAD_RIGHT;
    CHECK(s.frame() == Event::Preview && s.shows("tower", "legal"));
    s.held.player[0].buttons = PAD_A;
    CHECK(s.frame() == Event::Confirm && s.picked("tower", "legal"));
    s.held.player[0].buttons = s.held.player[1].buttons = 0;
    CHECK(s.frame() == Event::None);
    // One controller is enough.
    s.held.player[0] = {};
    CHECK(s.frame() == Event::None && s.press(1, PAD_LEFT) == Event::Preview && s.shows("harbor", "legal"));
    MenuInput ghost;
    ghost.pressed[0] = MENU_CONFIRM;
    CHECK(s.select.tick(ghost) == Event::None && s.picked("tower", "legal"));
}

void invalid_input() {
    Screen s;
    CHECK(s.select.choose("harbor", "alt1") && s.shows("harbor", "alt1"));
    const auto intact = [&] { return s.shows("harbor", "alt1") && s.select.pick() == StagePick{} && s.select.refused().empty(); };
    for (const char* id : {"gamma", "ARENA", "legal", "alt1", "arena/alt1"}) CHECK(!s.select.choose(id) && !s.select.choose(id, "legal") && intact());
    for (const char* id : {"alt3", "ALT1", "arena", "Legal"}) CHECK(!s.select.choose("arena", id) && intact());
    CHECK(!s.select.choose("tower", "alt1") && !s.select.choose("", "alt1") && !s.select.choose("", "legal") && intact());
    for (uint32_t buttons : {PAD_LEFT | PAD_RIGHT, PAD_X | PAD_Y, PAD_A | PAD_B, ~0u, uint32_t(PAD_ZL), uint32_t(PAD_L), uint32_t(PAD_R)})
        CHECK(s.press(0, buttons) == Event::None && intact());
    // Pointing at the stage again keeps its look. Pointing at the random entry and back does not.
    CHECK(s.select.choose("harbor") && intact());
    CHECK(s.select.choose("") && s.on_random() && s.press(0, PAD_X) == Event::None && s.select.choose("harbor", "alt1") && intact());

    // A bad catalog, setting or profile leaves the open screen as it was.
    Stages bad;
    const auto good = bad.list;
    const auto refused = [&](auto edit) {
        bad.list = good;
        edit(bad.list);
        return !s.select.open(bad, Alternates::On, 1) && intact();
    };
    CHECK(refused([](auto& l) { l.clear(); }));
    CHECK(refused([](auto& l) { l[1].id = "arena"; }));
    CHECK(refused([](auto& l) { l[4].id = ""; }));
    CHECK(refused([](auto& l) { l[0].alternates[2].id = "alt1"; }));
    CHECK(refused([](auto& l) { l[0].alternates[0].id = ""; }));
    CHECK(refused([](auto& l) { l[2].alternates[0].id = "legal"; }));
    CHECK(refused([](auto& l) { for (auto& x : l) x.offer = Offer::Disabled; }));
    CHECK(refused([](auto& l) { for (auto& x : l) x.geometry.camera.clear(); }));
    bad.list = good;
    CHECK(!s.select.open(bad, Alternates(3), 1) && !s.select.open(bad, Alternates(-1), 1) && !s.select.open(bad, Alternates::On, 1, Profile(2)) && intact());
}

void random_play() {
    // Whatever is pressed or asked for, the cursor and the pick are always one offered look with its own picture.
    static constexpr uint32_t buttons[] = {0, 0, PAD_LEFT, PAD_RIGHT, PAD_X, PAD_Y, PAD_A, PAD_B, PAD_PLUS, PAD_A | PAD_X};
    static const char* names[] = {"", "arena", "cellar", "harbor", "attic", "tower", "gamma"};
    static const char* looks[] = {"", "legal", "alt1", "alt2", "secret", "old"};
    const std::set<std::string> known{"arena/legal", "arena/alt1", "arena/alt2", "arena/secret", "cellar/legal", "cellar/alt1",
                                      "harbor/legal", "harbor/alt1", "tower/legal"};
    std::set<std::string> confirmed;
    for (uint32_t seed = 0; seed < 9; ++seed) {
        const auto mode = Alternates(seed % 3);
        Screen s(mode, seed);
        std::mt19937 random(seed);
        const auto below = [&](size_t n) { return size_t(random() % n); };
        bool sound = true, still = true;
        for (int n = 0; n < 4000; ++n) {
            const size_t what = below(12), stage = below(std::size(names)), look = below(std::size(looks));
            if (what == 0) s.select.choose(names[stage], looks[look]);
            const auto before = s.select.view(), picked = s.select.pick();
            for (auto& pad : s.held.player) pad.buttons = buttons[below(std::size(buttons))];
            const auto event = s.frame();
            const auto v = s.select.view();
            if (v != StagePick{}) sound &= known.contains(v.stage + "/" + (mode == Alternates::Random ? "legal" : v.variant)) &&
                                           v.preview == picture(v.stage, mode == Alternates::Random ? "legal" : v.variant);
            still &= (event == Event::Preview) != (v == before) && (event == Event::Confirm || s.select.pick() == picked);
            if (event != Event::Confirm) continue;
            const auto& p = s.select.pick();
            sound &= known.contains(p.stage + "/" + p.variant) && p.preview == picture(p.stage, p.variant);
            sound &= mode != Alternates::Off || p.variant == "legal";
            confirmed.insert(p.stage + "/" + p.variant);
        }
        CHECK(sound);
        CHECK(still);
    }
    CHECK(confirmed == known);                // the script did reach every one of them
}

void vanilla_bypass() {
    const auto play = [](Screen& s) {
        int acted = 0;
        for (uint32_t button : {PAD_RIGHT, PAD_X, PAD_A, PAD_PLUS, PAD_LEFT, PAD_B}) for (int port : {0, 1}) acted += s.press(port, button) != Event::None;
        return acted + s.select.choose("arena") + s.select.choose("arena", "alt1") + s.select.choose("");
    };
    Screen legacy, vanilla;
    vanilla.catalog.reads = 0;
    CHECK(play(vanilla) > 0);                 // the same screen, first in Legacy
    CHECK(vanilla.select.open(vanilla.catalog, Alternates::On, 1, Profile::Vanilla) && play(vanilla) == 0 && vanilla.catalog.reads == 0);
    CHECK(vanilla.select.view() == StagePick{} && vanilla.select.pick() == StagePick{} && vanilla.select.refused().empty());
    StageSelect fresh;
    CHECK(fresh.open(vanilla.catalog, Alternates::Random, 1, Profile::Vanilla) && vanilla.catalog.reads == 0 && fresh.view() == StagePick{});
    // Legacy is the default and reads once.
    CHECK(play(legacy) > 0 && legacy.catalog.reads == 1);
}
} // namespace

int main() {
    return run_cases("stage", {
        {"previews", previews}, {"alternates on, random and off", enabled_random_and_off},
        {"hidden and disabled", hidden_and_disabled}, {"seeded random", seeded_random},
        {"alternate order", alternate_order}, {"one changed value", one_changed_value}, {"incomplete exports", incomplete_exports},
        {"stage with several forms", several_forms},
        {"return navigation", return_navigation}, {"both controllers", both_controllers},
        {"invalid input", invalid_input}, {"random play", random_play}, {"Vanilla bypass", vanilla_bypass}});
}
