// SPDX-License-Identifier: GPL-3.0-or-later
// The snapshot a renderer draws from: both panels, the stage cursor and the match, and that looking changes nothing.
#include "../../game/presentation/fighter_screen.h"
#include "caller.h"
#include "cases.h"

using namespace caller;
using namespace os;
namespace {
Preview now(const Host& h) { return preview(h.menus); }
void to_fighters(Host& h) { h.tap(PAD_A, 0); h.tap(PAD_A, 0); CHECK(h.menus.place() == Place::Fighters); }

void both_panels() {
    Content content;
    Host h(content);
    to_fighters(h);
    auto p = now(h);
    for (int i : {0, 1}) CHECK(p.players[i].state == PlayerPanel::Choosing && p.players[i].port == i && p.players[i].fighter == "alpha");
    CHECK(p.players[0].tag == "AAA" && p.players[1].tag == "BBB" && p.players[0].outfit.id == "c0" && p.players[1].outfit.id == "c1");
    // One player's presses never show on the other's panel.
    for (int me : {0, 1}) for (uint32_t b : {PAD_RIGHT, PAD_X, PAD_R, PAD_A, PAD_Y, PAD_B, PAD_LEFT}) {
        const auto before = now(h);
        h.tap(me ? 0 : b, me ? b : 0);
        CHECK(now(h).players[1 - me] == before.players[1 - me] && now(h).players[me] != before.players[me]);
    }
    // Both at once, on one fighter: two outfits, and each is whole.
    h.tap(PAD_X, PAD_X);
    h.tap(PAD_A, PAD_A);
    p = now(h);
    CHECK(p.players[0].fighter == p.players[1].fighter && p.players[0].outfit.id != p.players[1].outfit.id);
    for (const auto& v : p.players) {
        const auto file = v.fighter + "-" + v.outfit.id;
        CHECK(v.state == PlayerPanel::Ready && v.outfit.portrait == file + "-portrait" && v.outfit.stock == file + "-stock" && v.outfit.costume == file + "-costume");
    }
}
void absent_and_back() {
    for (int gone : {0, 1}) {
        Content content;
        Host h(content);
        to_fighters(h);
        h.tap(PAD_A, PAD_A);
        const auto before = now(h);
        const auto kind = h.held.player[gone].kind;
        h.held.player[gone].kind = PadKind::None;
        h.step();
        const auto p = now(h);
        CHECK(p.players[gone].state == PlayerPanel::Absent && p.players[gone].fighter.empty() && p.players[gone].outfit == Outfit{});
        CHECK(p.players[gone].tag == before.players[gone].tag && p.players[1 - gone] == before.players[1 - gone]);
        CHECK(h.renderer.panels[gone].first.empty() && !h.renderer.unavailable[gone]);
        h.held.player[gone].kind = kind;
        h.step();
        CHECK(now(h) == before);
    }
}
void connection_and_match_lifetime() {
    Content content;
    auto setup = Host::named();
    setup.friendlies.rotation = Rotation::Same;
    Host h(content, setup);
    auto reconnect = [&](Place place) {
        CHECK(now(h).place == place && now(h).players[1].state == PlayerPanel::Choosing);
        h.held.player[1].kind = PadKind::None;
        h.step();
        CHECK(now(h).players[1].state == PlayerPanel::Absent && now(h).players[1].outfit == Outfit{});
        h.held.player[1].kind = PadKind::Pro;
        h.step();
        CHECK(now(h).players[1].state == PlayerPanel::Choosing);
    };
    reconnect(Place::Title);
    h.tap(PAD_A, 0);
    reconnect(Place::Main);
    h.tap(PAD_UP, 0);
    h.tap(PAD_A, 0);
    reconnect(Place::Replays);
    h.tap(PAD_B, 0);
    h.tap(PAD_UP, 0);
    h.tap(PAD_A, 0);
    reconnect(Place::Options);
    for (uint32_t b : {PAD_B, PAD_UP, PAD_UP, PAD_A}) h.tap(b, 0);
    h.tap(PAD_A, PAD_A);
    h.tap(PAD_PLUS, 0);
    CHECK(h.tap(PAD_A, 0) == Go::Game);
    const auto pick = now(h).match;
    CHECK(pick && pick->players[1].state == PlayerPanel::Ready);
    CHECK(h.menus.fighters().set_tag(1, "NEXT"));
    CHECK(now(h).match == pick && h.menus.game().players[1].tag == "BBB");
    h.held.player[1].kind = PadKind::None;
    CHECK(h.finish(Outcome::Tie) == Go::Moved && now(h).place == Place::Results);
    CHECK(now(h).players[1].state == PlayerPanel::Absent && now(h).match == pick);
    CHECK(h.tap(PAD_A, 0) == Go::Stay);
    h.held.player[1].kind = PadKind::Pro;
    h.step();
    CHECK(now(h).players[1].tag == "NEXT" && now(h).players[1].state == PlayerPanel::Ready);
    CHECK(h.tap(PAD_A, 0) == Go::Game && now(h).match == pick);
}
void teams_and_tags() {
    Content content;
    Host h(content);
    to_fighters(h);
    CHECK(h.menus.fighters().set_team(1, Team::Red) && now(h).players[1].team == Team::Red && now(h).players[1].outfit.color == Team::Red);
    CHECK(now(h).players[0].team == Team::None && !now(h).players[1].glow);
    CHECK(h.menus.fighters().set_team(0, Team::Blue, true) && now(h).players[0].glow && now(h).players[0].team == Team::Blue);
    const auto screen = fighter_screen(h.menus.fighters(), content.fighters.list, [](const std::string& id) { return id; });
    const auto place = [&](const std::string& id, int port) {
        for (size_t i = 0; i < screen.size(); ++i) if (screen[i].id == id && screen[i].port == port) return int(i);
        return -1;
    };
    CHECK(place("glow-blue", 0) >= 0 && place("glow-blue", 0) < place("panel-p1-empty", 0) && place("team-blue", 0) > 0);
    CHECK(place("team-red", 1) > place("panel-p2-empty", 1) && place("glow-red", 1) < 0);
    CHECK((missing_layers(screen, {"background", "top-frame-and-back", "mode-plate", "logo-energy-back", "logo", "bottom-bar",
        "button-hints", "cell-selected-p1", "token-p1", "panel-p1-empty"}) ==
        std::vector<std::string>{"cell-empty", "cell-selected-p2", "glow-blue", "panel-p2-empty", "team-blue", "team-red", "token-p2"}));
    // A tag moves nothing but its own panel, whatever is in it.
    const std::string long_tag(300, 'W');
    const auto other = now(h).players[0];
    CHECK(h.menus.fighters().set_tag(1, long_tag) && now(h).players[1].tag == long_tag && now(h).players[0] == other);
    CHECK(!h.menus.fighters().set_tag(0, long_tag) && now(h).players[0] == other);
}
void stage_cursor_and_match() {
    Content content;
    Host h(content);
    to_fighters(h);
    CHECK(now(h).stage == StagePanel{} && !now(h).match);
    h.tap(PAD_A, PAD_A);
    h.tap(PAD_PLUS, 0);
    CHECK(now(h).stage == StagePanel{StagePanel::Look, {"arena", "legal", "arena-picture"}} && !now(h).match);
    h.tap(PAD_X, 0);
    CHECK(now(h).stage == StagePanel{StagePanel::Look, {"arena", "alt1", "arena-alt1-picture"}});
    h.tap(PAD_LEFT, 0);
    CHECK(now(h).stage == StagePanel{StagePanel::AnyStage, {}} && !now(h).match);
    const auto players = now(h).players;
    CHECK(h.tap(0, PAD_A) == Go::Game);
    // The cursor stayed on the random entry. What came out of it is only in the match.
    auto p = now(h);
    CHECK(p.place == Place::Play && p.playing == Go::Game && p.stage == StagePanel{} && p.match && p.match->players == players);
    CHECK(!p.match->stage.stage.empty() && p.match->stage.variant == "legal" && p.match->stage.preview == p.match->stage.stage + "-picture");
    const auto match = p.match;
    CHECK(!p.score && h.finish(Outcome::PlayerTwo) == Go::Moved);
    p = now(h);
    CHECK(p.place == Place::Results && p.playing == Go::Stay && p.match == match && p.score == Score{{0, 1}, 0});
    h.tap(PAD_A, 0);
    CHECK(now(h).place == Place::Fighters && !now(h).match && !now(h).score && now(h).players == players);

    auto s = Host::named();
    s.alternates = Alternates::Random;
    Host any(content, s);
    to_fighters(any);
    any.tap(PAD_A, PAD_A);
    any.tap(PAD_PLUS, 0);
    CHECK(now(any).stage == StagePanel{StagePanel::AnyLook, {"arena", "", "arena-picture"}});
}
void other_screens() {
    Content content;
    Host h(content);
    CHECK(now(h).place == Place::Title && !now(h).entry);
    h.tap(PAD_A, 0);
    CHECK(now(h).entry == MainEntry::Versus);
    h.tap(PAD_UP, 0);
    h.menus.replays().finished({"", "settings", {h.held}, 5});
    h.tap(PAD_A, 0);
    auto p = now(h);
    CHECK(p.place == Place::Replays && !p.entry && p.replay == 0 && p.replays.size() == 1 &&
          p.replays[0] == ReplayRow{"replay-000001", Playable::Ready, 1});
    CHECK(h.tap(PAD_A, 0) == Go::Replay);
    p = now(h);
    CHECK(p.playing == Go::Replay && !p.match && p.replays.empty());    // its players are not the ones in fighter select
    h.finish(Outcome::PlayerOne);
    h.tap(PAD_B, 0);
    h.menus.replays().finished({"", "settings", {h.held, h.held}, 5});
    h.tap(PAD_A, 0);
    CHECK(now(h).replays.size() == 2 && now(h).replay == 0);
    h.tap(PAD_DOWN, 0);
    CHECK(now(h).replay == 1 && now(h).replays[1].id == "replay-000001");
    h.tap(PAD_B, 0);
    h.tap(PAD_UP, 0);
    h.tap(PAD_A, 0);
    h.tap(PAD_DOWN, PAD_R);
    p = now(h);
    CHECK(p.place == Place::Options && p.options[0].id == "b" && p.options[1].id == "manual_landing" && p.replays.empty());
}
void solo_practice() {
    for (int me : {0, 1}) {
        Content content;
        Host h(content);
        const auto tap = [&](uint32_t b) { return me ? h.tap(0, b) : h.tap(b, 0); };
        h.held.player[1 - me].kind = PadKind::None;
        for (uint32_t b : {PAD_A, PAD_DOWN, PAD_A, PAD_A, PAD_PLUS}) tap(b);
        CHECK(now(h).place == Place::Stages && tap(PAD_A) == Go::Practice);
        const auto p = now(h);
        CHECK(p.playing == Go::Practice && p.match && p.match->players[me].state == PlayerPanel::Ready && p.match->players[me].outfit.complete());
        CHECK(p.match && p.match->players[1 - me].state == PlayerPanel::Absent && p.match->players[1 - me].fighter.empty());
        CHECK(h.finish(Outcome::NoContest) == Go::Moved && now(h).place == Place::Fighters && !now(h).match);
    }
}
void missing_pictures() {
    Content content;
    Host h(content);
    for (const auto& f : content.fighters.list) for (const auto& o : f.outfits) { h.renderer.pictures.insert(o.portrait); h.renderer.pictures.insert(o.stock); }
    h.renderer.pictures.erase("alpha-c2-stock");
    h.renderer.pictures.erase("alpha-c3-portrait");
    to_fighters(h);
    CHECK(h.renderer.panels[0] == std::pair<std::string, std::string>("alpha-c0-portrait", "alpha-c0-stock"));
    for (const char* id : {"c2", "c3", "c4"}) {             // c1 is on player two
        h.tap(PAD_X, 0);
        const auto p = now(h);
        CHECK(p.players[0].outfit.id == id);                // the pick is the player's, whatever can be drawn
        const bool whole = p.players[0].outfit.id == "c4";
        CHECK(h.renderer.unavailable[0] == !whole && h.renderer.panels[0].first.empty() == !whole && h.renderer.panels[0].second.empty() == !whole);
        CHECK(!h.renderer.unavailable[1] && h.renderer.panels[1].first == "alpha-c1-portrait");
    }
}
void looking_changes_nothing() {
    static constexpr uint32_t buttons[] = {0, 0, PAD_A, PAD_A, PAD_A, PAD_B, PAD_PLUS, PAD_PLUS, PAD_X, PAD_Y, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_R};
    int seen = 0;
    for (unsigned seed = 0; seed < 4; ++seed) {
        Content one, two;
        auto s = Host::named();
        s.alternates = Alternates::Random;
        s.friendlies.rotation = Rotation::Random;
        Menus looked, alone;
        CHECK(looked.open(one.sources(), s) && alone.open(two.sources(), s));
        std::mt19937 random(seed);
        driver::Pads pads{{{PadKind::GameCube}, {PadKind::Pro}}};
        bool same = true;
        for (int n = 0; n < 4000; ++n) {
            for (auto& pad : pads.player) pad.buttons = buttons[random() % std::size(buttons)];
            pads.player[1].kind = random() % 200 ? PadKind::Pro : PadKind::None;
            const auto step = [&](Menus& m) {
                return m.place() == Place::Play ? m.ended(Outcome(n % 4), pads, {"", "settings", {pads}, 5}) : m.frame(pads);
            };
            const int calls = one.all_calls();
            const auto first = preview(looked);
            same &= preview(looked) == first && preview(looked) == first && one.all_calls() == calls && preview(alone) == first;
            same &= step(looked) == step(alone);
            seen |= 1 << int(first.place);
            // What must hold in any snapshot.
            same &= first.match.has_value() == (first.place == Place::Results || (first.place == Place::Play && first.playing != Go::Replay));
            for (const auto& v : first.players) same &= v.state == PlayerPanel::Absent ? v.outfit == Outfit{} : v.outfit.complete();
            if (first.match) same &= !first.match->stage.stage.empty() && !first.match->stage.variant.empty();
        }
        CHECK(same && one.settings == two.settings && one.fighters.tags == two.fighters.tags && one.games.size() == two.games.size());
        CHECK(one.all_calls() == two.all_calls());
    }
    CHECK(seen == 0x1FE);                                   // every place but Closed
}
void vanilla() {
    Content content;
    auto s = Host::named();
    s.profile = Profile::Vanilla;
    Host h(content, s);
    h.tap(PAD_A, PAD_A);
    CHECK(h.opened && now(h) == Preview{} && content.all_calls() == 0);
}
} // namespace

int main() {
    return run_cases("preview", {{"both panels", both_panels}, {"absent and back", absent_and_back}, {"teams and tags", teams_and_tags},
        {"stage cursor and match", stage_cursor_and_match}, {"other screens", other_screens}, {"solo practice", solo_practice}, {"missing pictures", missing_pictures},
        {"connection and match lifetime", connection_and_match_lifetime}, {"looking changes nothing", looking_changes_nothing}, {"Vanilla", vanilla}});
}
