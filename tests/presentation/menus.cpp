// SPDX-License-Identifier: GPL-3.0-or-later
// By controller from the title through both selections to a game, the results and back.
#include "../../game/presentation/menus.h"
#include "../../game/presentation/screens.h"
#include "cases.h"
#include "synthetic.h"

using namespace presentation;
using namespace os;
namespace {
struct Content final : StageCatalog, OptionStore, ReplayStore {
    synthetic::Catalog fighters;
    std::vector<Stage> list;
    std::map<std::string, std::string> settings, games;
    int calls = 0;
    Content() {
        const auto one = [](const char* n) { return Field{n, 1}; };
        const Geometry g{{one("floor")}, {one("ledge")}, {one("1x"), one("1y"), one("2x"), one("2y")}, {one("box")}, {one("l"), one("r"), one("t"), one("b")}};
        for (const char* id : {"arena", "harbor", "cellar"}) list.push_back({id, std::string(id) + "-preview", g, {{"alt1", "alt", g}}});
        list[2].offer = Offer::Hidden;
    }
    std::vector<Stage> stages() override { ++calls; return list; }
    std::string load(const std::string& n) override { ++calls; return settings.contains(n) ? settings[n] : ""; }
    bool save(const std::string& n, const std::string& t) override { ++calls; settings[n] = t; return true; }
    std::vector<std::string> names() override { ++calls; std::vector<std::string> n; for (const auto& f : games) n.push_back(f.first); return n; }
    std::optional<std::string> read(const std::string& n) override { ++calls; if (!games.contains(n)) return {}; return games[n]; }
    bool write(const std::string& n, const std::string& d) override { ++calls; games[n] = d; return true; }
    Sources sources() { return {fighters, *this, *this, *this}; }
};
SessionSetup session(Rotation rotation = Rotation::Off, bool competitive = false) {
    SessionSetup s;
    s.build = "build 1";
    s.names = {"AAA", "BBB"};
    s.friendlies.rotation = rotation;
    s.competitive = competitive;
    return s;
}
struct Player {
    Content content;
    Menus menus;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};
    explicit Player(SessionSetup s = session()) { CHECK(menus.open(content.sources(), s)); CHECK(menus.frame(held) == Go::Stay); }
    Go tap(uint32_t one, uint32_t two) {
        held.player[0].buttons = one; held.player[1].buttons = two;
        const auto g = menus.frame(held);
        const auto place = menus.place();
        // Still held on the next screen. Fighter select shows its panels in its first frame, and nothing else happens.
        const auto next = menus.frame(held);
        CHECK(menus.place() == place && (next == Go::Stay || (g == Go::Moved && place == Place::Fighters)));
        for (int i = 0; i < 3; ++i) CHECK(menus.frame(held) == Go::Stay && menus.place() == place);
        held.player[0].buttons = held.player[1].buttons = 0;
        CHECK(menus.frame(held) == Go::Stay);
        return g;
    }
    Go press(int port, uint32_t b) { return port ? tap(0, b) : tap(b, 0); }
    bool go(int port, uint32_t b, Place place) { return press(port, b) == Go::Moved && menus.place() == place; }
    void pick(MainEntry e, int port = 0) {
        for (int i = 0; i < ENTRIES && menus.focus() != e; ++i) press(port, PAD_DOWN);
        CHECK(menus.focus() == e);
    }
    void to_stages(int port = 0) {
        CHECK(go(port, PAD_A, Place::Main) && go(port, PAD_A, Place::Fighters));
        CHECK(tap(PAD_A, PAD_A) == Go::Moved && go(port, PAD_PLUS, Place::Stages));
    }
    Recording recording() const { return {"", "settings", {held, held}, 5}; }
    Go end(Outcome o = Outcome::PlayerTwo) { return menus.ended(o, held, recording()); }
};

void there_and_back() {
    for (int me : {0, 1}) {
        Player p;
        CHECK(p.menus.place() == Place::Title && p.press(me, PAD_B) == Go::Stay && p.go(me, me ? PAD_PLUS : PAD_A, Place::Main));
        CHECK(p.menus.focus() == MainEntry::Versus && p.go(me, PAD_A, Place::Fighters));
        // Start does nothing until both have confirmed.
        CHECK(p.press(me, PAD_PLUS) == Go::Stay && p.press(me, PAD_X) == Go::Moved && p.press(me, PAD_A) == Go::Moved && p.press(me, PAD_PLUS) == Go::Stay);
        CHECK(p.press(1 - me, PAD_A) == Go::Moved && p.go(me, PAD_PLUS, Place::Stages));
        CHECK(p.press(me, PAD_RIGHT) == Go::Moved && p.go(me, PAD_B, Place::Fighters) && p.menus.game().players[0].confirmed && p.menus.game().players[1].confirmed);
        CHECK(p.go(1 - me, PAD_PLUS, Place::Stages) && p.menus.stage_screen().view().stage == "harbor");
        CHECK(p.press(1 - me, PAD_X) == Go::Moved && p.press(me, PAD_A) == Go::Game && p.menus.place() == Place::Play);
        const auto game = p.menus.game();
        CHECK(game.stage == StagePick{"harbor", "alt1", "alt"} && game.players[0].tag == "AAA" && game.players[0].preview != game.players[1].preview);
        CHECK(p.press(me, PAD_B) == Go::Stay && p.press(me, PAD_A) == Go::Stay && p.menus.place() == Place::Play);
        CHECK(p.end() == Go::Moved && p.menus.place() == Place::Results && p.end() == Go::Stay && p.content.games.size() == 1);
        CHECK(p.go(me, PAD_A, Place::Fighters) && p.menus.game().players[me].confirmed && p.menus.after_game().score().wins[1] == 1);
        // All the way out, one step per press.
        CHECK(p.press(me, PAD_B) == Go::Moved && p.menus.place() == Place::Fighters && p.go(me, PAD_B, Place::Main) && p.go(me, PAD_B, Place::Title));
        // And in again. The pick that was not taken back is still there.
        CHECK(p.go(me, PAD_A, Place::Main) && p.go(me, PAD_A, Place::Fighters) && p.menus.game().players[1 - me].confirmed && !p.menus.game().players[me].confirmed);
        CHECK(p.press(me, PAD_A) == Go::Moved && p.go(me, PAD_PLUS, Place::Stages) && p.menus.stage_screen().view() == StagePick{"harbor", "alt1", "alt"});
    }
}
void friendlies_and_competition() {
    Player p(session(Rotation::RoundRobin));
    p.to_stages();
    CHECK(p.press(0, PAD_A) == Go::Game && p.menus.game().stage.stage == "arena");
    for (const char* next : {"harbor", "arena", "harbor"}) CHECK(p.end(Outcome::Tie) == Go::Moved && p.press(1, PAD_A) == Go::Game && p.menus.game().stage.stage == next);
    CHECK(p.end() == Go::Moved && p.go(0, PAD_B, Place::Fighters) && p.menus.after_game().score().ties == 3 && p.content.games.size() == 4);
    auto s = session(Rotation::Same);
    s.friendlies.skip_results = true;
    Player skip(s);
    skip.to_stages(1);
    CHECK(skip.press(0, PAD_A) == Go::Game && skip.end() == Go::Game && skip.menus.place() == Place::Play && skip.end() == Go::Game);
    skip.held.player[1].buttons = PAD_B;
    CHECK(skip.end() == Go::Moved && skip.menus.place() == Place::Fighters && skip.menus.frame(skip.held) == Go::Stay && skip.menus.game().players[1].confirmed);
    // The same settings in a competitive session.
    s.competitive = true;
    Player set(s);
    set.to_stages();
    CHECK(set.press(0, PAD_A) == Go::Game && set.end() == Go::Moved && set.menus.place() == Place::Results && set.go(0, PAD_A, Place::Fighters));
}
void refused_rematch() {
    for (auto rotation : {Rotation::Same, Rotation::Random, Rotation::RoundRobin})
    for (bool skip : {false, true}) for (int port : {0, 1}) {
        auto s = session(rotation);
        s.friendlies.skip_results = skip;
        s.seed = 573;
        Player p(s), reference(s);
        auto next = [&](Player& player) {
            auto e = player.end(Outcome::PlayerOne);
            if (!skip) {
                CHECK(e == Go::Moved && player.menus.place() == Place::Results);
                e = player.press(port, PAD_A);
            }
            CHECK(e == Go::Game);
        };
        for (auto* player : {&p, &reference}) {
            player->to_stages();
            CHECK(player->press(0, PAD_A) == Go::Game);
            next(*player);
        }
        auto& m = p.menus;
        const auto settings = m.match_settings();
        const auto stage = m.game().stage;
        const auto games = p.content.games;
        for (int i = 0; i < 3; ++i) {
            const auto old = m.friendly_launch();
            CHECK(m.cancel_launch(p.held, port) == Go::Moved);
            CHECK(!m.match_settings() && m.refused_seat() == port && m.can_retry_rematch());
            const auto status = fighter_status(preview(m)).id;
            CHECK(status.starts_with(port ? "P2" : "P1") && status.find("retry") != std::string::npos);
            CHECK(p.press(port, i ? PAD_A : PAD_PLUS) == Go::Stay && m.place() == Place::Fighters);
            CHECK(p.press(port, PAD_A) == Go::Game);
            CHECK(m.friendly_launch() && m.friendly_launch() != old && m.game().stage == stage);
            CHECK(m.after_game().score().wins[0] == 1 && m.match_settings() == settings && p.content.games == games);
        }
        for (int i = 0; i < 8; ++i) {
            next(p);
            next(reference);
            CHECK(m.game().stage == reference.menus.game().stage);
            CHECK(m.after_game().score() == reference.menus.after_game().score());
        }
        CHECK(m.cancel_launch(p.held) == Go::Moved);
        CHECK(m.frame(p.held) == Go::Stay);
        const auto pad = p.held.player[1-port];
        p.held.player[1-port] = {};
        p.held.player[port].buttons = PAD_A;
        CHECK(m.frame(p.held) != Go::Game && m.place() == Place::Fighters);
        p.held.player[port].buttons = 0;
        p.held.player[1-port] = pad;
        m.frame(p.held);
        CHECK(p.go(port, PAD_PLUS, Place::Stages) && p.press(port, PAD_A) == Go::Game);
        CHECK(m.after_game().score() == Score{});
        CHECK(m.cancel_launch(p.held) == Go::Moved && !m.can_retry_rematch());
    }
}

void practice() {
    for (int me : {0, 1}) {
        Player p;
        CHECK(p.go(me, PAD_A, Place::Main));
        p.pick(MainEntry::Practice, me);
        p.held.player[1 - me] = {};                          // alone
        CHECK(p.go(me, PAD_A, Place::Fighters) && p.press(me, PAD_PLUS) == Go::Stay && p.press(me, PAD_A) == Go::Moved);
        CHECK(p.go(me, PAD_PLUS, Place::Stages) && p.press(me, PAD_A) == Go::Practice && p.end() == Go::Moved && p.menus.place() == Place::Fighters);
        CHECK(p.content.games.empty() && p.menus.after_game().score() == Score{});
        // The same player alone cannot start a versus game.
        CHECK(p.press(me, PAD_B) == Go::Moved && p.go(me, PAD_B, Place::Main));
        p.pick(MainEntry::Versus, me);
        CHECK(p.go(me, PAD_A, Place::Fighters) && p.press(me, PAD_A) == Go::Moved && p.press(me, PAD_PLUS) == Go::Stay);
    }
    Player set(session(Rotation::Off, true));
    CHECK(set.go(0, PAD_A, Place::Main));
    for (auto e : {MainEntry::Options, MainEntry::Replays, MainEntry::Versus, MainEntry::Options}) CHECK(set.press(0, PAD_DOWN) == Go::Moved && set.menus.focus() == e);
    for (auto e : {MainEntry::Versus, MainEntry::Replays}) CHECK(set.press(1, PAD_UP) == Go::Moved && set.menus.focus() == e);
}
void options_and_replays() {
    for (int me : {0, 1}) {
        Player p;
        CHECK(p.go(me, PAD_A, Place::Main));
        p.pick(MainEntry::Options, me);
        CHECK(p.go(me, PAD_A, Place::Options) && p.press(me, PAD_RIGHT) == Go::Moved && p.go(me, PAD_B, Place::Main) && p.menus.focus() == MainEntry::Options);
        CHECK(p.content.settings.contains(me ? "BBB" : "AAA") && !p.content.settings.contains(me ? "AAA" : "BBB") && p.menus.options().value(me, "a") == 1);
        p.pick(MainEntry::Replays, me);
        CHECK(p.go(me, PAD_A, Place::Replays) && p.press(me, PAD_A) == Go::Stay && p.go(me, PAD_B, Place::Main));
        p.menus.replays().finished(p.recording());
        CHECK(p.go(me, PAD_A, Place::Replays) && p.press(me, PAD_A) == Go::Replay && p.menus.place() == Place::Play && p.menus.replays().pick()->settings == "settings");
        // A replay is not a game: no score, no new file, and back to the list.
        CHECK(p.end() == Go::Moved && p.menus.place() == Place::Replays && p.content.games.size() == 1 && p.menus.after_game().score() == Score{});
        CHECK(p.go(me, PAD_B, Place::Main));
        p.pick(MainEntry::Versus, me);
        CHECK(p.go(me, PAD_A, Place::Fighters));
    }
}
void disconnect_on_stage_select() {
    for (int missing : {0, 1}) {
        Player p;
        p.to_stages();
        const auto kind = p.held.player[missing].kind;
        p.held.player[missing].kind = PadKind::None;
        CHECK(p.go(1 - missing, PAD_A, Place::Fighters));
        CHECK(!p.menus.game().players[missing].plugged);
        CHECK(p.press(1 - missing, PAD_PLUS) == Go::Stay);
        p.held.player[missing].kind = kind;
        CHECK(p.menus.frame(p.held) == Go::Stay);
        CHECK(p.go(missing, PAD_PLUS, Place::Stages));
        CHECK(p.press(missing, PAD_A) == Go::Game);
        CHECK(p.end() == Go::Moved && p.menus.place() == Place::Results);
    }
}
void reconnect_with_held_buttons() {
    for (const auto kind : {PadKind::Pro, PadKind::GameCube}) for (uint32_t held : {PAD_PLUS, PAD_B, PAD_X, PAD_A}) {
        Player p;
        CHECK(p.go(1, PAD_A, Place::Main) && p.go(1, PAD_A, Place::Fighters));
        CHECK(p.press(1, PAD_RIGHT) == Go::Moved && p.press(1, PAD_X) == Go::Moved);
        CHECK(p.tap(PAD_A, PAD_A) == Go::Moved);
        const auto picks = p.menus.game().players;
        CHECK(p.go(1, PAD_PLUS, Place::Stages));
        CHECK(p.press(1, PAD_RIGHT) == Go::Moved && p.press(1, PAD_X) == Go::Moved);
        const auto stage = p.menus.stage_screen().view();
        CHECK(stage == StagePick{"harbor", "alt1", "alt"});
        p.held.player[1].kind = PadKind::None;
        CHECK(p.go(0, PAD_A, Place::Fighters));
        CHECK(!p.menus.can_continue());
        p.held.player[1].kind = kind;
        CHECK(p.press(1, held) == Go::Stay);
        CHECK(p.menus.place() == Place::Fighters && p.menus.can_continue());
        CHECK(p.menus.game().players == picks);
        CHECK(p.go(1, PAD_PLUS, Place::Stages));
        CHECK(p.menus.stage_screen().view() == stage);
        CHECK(p.press(1, PAD_A) == Go::Game);
        CHECK(p.menus.game().players == picks && p.menus.game().stage == stage);
    }
}
void nothing_to_offer() {
    Player p;
    for (auto& s : p.content.list) s.offer = Offer::Disabled;
    CHECK(p.go(0, PAD_A, Place::Main) && p.go(0, PAD_A, Place::Fighters) && p.tap(PAD_A, PAD_A) == Go::Moved && p.press(0, PAD_PLUS) == Go::Stay && p.menus.place() == Place::Fighters);
    p.content.list[0].offer = Offer::Enabled;
    CHECK(p.go(0, PAD_PLUS, Place::Stages));
    // A session that cannot open leaves the one that is there.
    auto bad = session();
    bad.build = "";
    CHECK(!p.menus.open(p.content.sources(), bad));
    bad = session();
    bad.names = {"AAA", "AAA"};
    CHECK(!p.menus.open(p.content.sources(), bad));
    bad = session();
    bad.profile = Profile(2);
    CHECK(!p.menus.open(p.content.sources(), bad));
    CHECK(!p.menus.open(p.content.sources(), session(Rotation(4))));
    Content empty;
    empty.fighters.list.clear();
    CHECK(!p.menus.open(empty.sources(), session()) && p.menus.place() == Place::Stages);
}
void random_walk() {
    // Whatever both press, every place can be reached and none is a dead end.
    static constexpr uint32_t buttons[] = {0, 0, PAD_A, PAD_A, PAD_A, PAD_B, PAD_PLUS, PAD_PLUS, PAD_X, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_R};
    int visits[9] = {}, played = 0;
    for (unsigned seed = 0; seed < 6; ++seed) {
        Player p(session(Rotation(seed % 4)));
        std::mt19937 random(seed);
        int quiet = 0, longest = 0;
        for (int n = 0; n < 6000; ++n) {
            for (auto& pad : p.held.player) pad.buttons = buttons[random() % std::size(buttons)];
            auto before = p.menus.place();
            const auto go = before == Place::Play ? p.end(Outcome(random() % 4)) : p.menus.frame(p.held);
            played += go == Go::Game || go == Go::Practice || go == Go::Replay;
            ++visits[int(p.menus.place())];
            quiet = p.menus.place() == before ? quiet + 1 : 0;
            longest = std::max(longest, quiet);
        }
        CHECK(longest < 2000);
        // From anywhere B leads out to the title.
        p.held.player[0].buttons = p.held.player[1].buttons = 0;
        if (p.menus.place() == Place::Play) p.end();
        else p.menus.frame(p.held);
        p.menus.frame(p.held);
        for (int i = 0; i < 6; ++i) p.press(0, PAD_B);
        CHECK(p.menus.place() == Place::Title);
    }
    for (int i = 1; i < 9; ++i) CHECK(visits[i] > 0);
    CHECK(visits[0] == 0 && played > 20);
}
void vanilla_bypass() {
    Player p;
    p.to_stages();
    const int calls = p.content.calls, reads = p.content.fighters.reads, writes = p.content.fighters.writes;
    auto s = session();
    s.profile = Profile::Vanilla;
    CHECK(p.menus.open(p.content.sources(), s) && p.menus.place() == Place::Closed);
    for (uint32_t b = 1; b <= PAD_STICK_R; b <<= 1) for (int port : {0, 1}) CHECK(p.press(port, b) == Go::Stay);
    CHECK(p.end() == Go::Stay && p.menus.place() == Place::Closed && p.menus.game().players[0] == View{} && p.menus.game().stage == StagePick{});
    CHECK(p.content.calls == calls && p.content.fighters.reads == reads && p.content.fighters.writes == writes);
}
} // namespace

int main() {
    return run_cases("menu", {{"title to play and back", there_and_back}, {"friendlies and competition", friendlies_and_competition}, {"refused rematch", refused_rematch}, {"practice", practice},
        {"options and replays", options_and_replays}, {"nothing to offer", nothing_to_offer},
        {"unplug during stage select", disconnect_on_stage_select}, {"held P2 reconnect and stage alternate", reconnect_with_held_buttons}, {"random walk", random_walk}, {"Vanilla bypass", vanilla_bypass}});
}
