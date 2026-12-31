// SPDX-License-Identifier: GPL-3.0-or-later
// Long runs of games with made-up results, from the end of one to the start of the next.
#include "../../game/presentation/friendlies.h"
#include "cases.h"
#include <set>

using namespace presentation;
using namespace os;
namespace {
StagePick pick(const char* stage, const char* variant = "legal") { return {stage, variant, std::string(stage) + "-preview"}; }
const std::vector<StagePick> pool{pick("arena"), pick("arena", "alt1"), pick("harbor"), pick("tower")};
struct Night {
    MenuPads pads;
    Friendlies games;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};
    Night(FriendlySettings settings, StagePick first = pool[0], uint32_t seed = 1, bool competitive = false, Profile profile = Profile::Legacy) {
        CHECK(games.open(pool, first, settings, seed, competitive, profile));
        pads.read(held);
    }
    Next end(Outcome o = Outcome::PlayerOne) { return games.finished(o, pads.read(held)); }
    Next frame() { return games.tick(pads.read(held)); }
    Next tap(uint32_t one, uint32_t two) {
        held.player[0].buttons = one; held.player[1].buttons = two;
        const auto n = frame();
        held.player[0].buttons = held.player[1].buttons = 0;
        CHECK(frame() == Next::None);
        return n;
    }
};

void results_and_rematch() {
    for (int me : {0, 1}) {
        const auto press = [&](Night& n, uint32_t b) { return me ? n.tap(0, b) : n.tap(b, 0); };
        Night same({Rotation::Same});
        CHECK(same.frame() == Next::None && press(same, PAD_A) == Next::None);           // still playing
        for (int i = 0; i < 20; ++i) CHECK(same.end() == Next::Results && same.end() == Next::None && press(same, PAD_A) == Next::Game && same.games.stage() == pool[0]);
        CHECK(same.end() == Next::Results && press(same, PAD_X) == Next::None && press(same, PAD_B) == Next::Select && press(same, PAD_A) == Next::None);
        CHECK(same.games.score() == Score{{21, 0}, 0});
        // Off is the usual way, also with skip left on.
        for (bool skip : {false, true}) {
            Night off({Rotation::Off, skip});
            CHECK(off.end() == Next::Results && press(off, PAD_A) == Next::Select && off.games.stage() == pool[0]);
        }
    }
    Night n({Rotation::Same});
    CHECK(n.end() == Next::Results && n.tap(PAD_A, PAD_B) == Next::None && n.tap(PAD_A, PAD_A) == Next::Game);
}
void round_robin() {
    Night n({Rotation::RoundRobin, true}, pool[2]);
    for (int i = 3; i < 43; ++i) CHECK(n.end() == Next::Game && n.games.stage() == pool[size_t(i) % 4]);
    // Catalog paths can change without changing the identity of a stage or variant.
    Night local_art({Rotation::RoundRobin, true}, {"arena", "alt1", "local-picture"});
    CHECK(local_art.end() == Next::Game && local_art.games.stage() == pool[2]);
    // The menu offers only legal looks in the rotation pool, even after an alternate pick.
    Night alternate({Rotation::RoundRobin, true}, pick("harbor", "evening"));
    CHECK(alternate.end() == Next::Game && alternate.games.stage() == pool[3]);
    Night outside({Rotation::RoundRobin, true}, pick("cellar", "secret"));
    CHECK(outside.games.stage().stage == "cellar" && outside.end() == Next::Game && outside.games.stage() == pool[0]);
    Night same({Rotation::Same, true}, pick("cellar", "secret"));
    CHECK(same.end() == Next::Game && same.games.stage() == pick("cellar", "secret"));
}
void random_rotation() {
    Night here({Rotation::Random, true}, pool[0], 7), there({Rotation::Random, true}, pool[0], 7), other({Rotation::Random, true}, pool[0], 8);
    auto reversed = pool;
    std::reverse(reversed.begin(), reversed.end());
    CHECK(there.games.open(reversed, pool[0], {Rotation::Random, true}, 7, false));
    Night ordered({Rotation::RoundRobin, true});
    CHECK(ordered.games.open(reversed, pool[0], {Rotation::RoundRobin, true}, 7, false));
    CHECK(ordered.end() == Next::Game && ordered.games.stage() == reversed.front());
    int counts[4] = {};
    bool same = true, differs = false;
    for (int i = 0; i < 400; ++i) {
        CHECK(here.end() == Next::Game && there.end(Outcome::Tie) == Next::Game && other.end() == Next::Game);
        same &= here.games.stage() == there.games.stage();
        differs |= here.games.stage() != other.games.stage();
        for (int k = 0; k < 4; ++k) counts[k] += here.games.stage() == pool[size_t(k)];
    }
    CHECK(same && differs);
    for (int c : counts) CHECK(c > 70 && c < 130);
}
void ties_and_no_contest() {
    for (auto rotation : {Rotation::Same, Rotation::RoundRobin}) for (bool skip : {false, true}) {
        Night n({rotation, skip});
        const Outcome run[] = {Outcome::Tie, Outcome::PlayerTwo, Outcome::NoContest, Outcome::Tie, Outcome::PlayerOne, Outcome::PlayerTwo};
        int games = 0;
        for (auto o : run) {
            CHECK(n.end(o) == (skip ? Next::Game : Next::Results));
            if (!skip) CHECK(n.tap(0, PAD_A) == Next::Game);
            ++games;
            CHECK(n.games.stage() == pool[rotation == Rotation::Same ? 0 : size_t(games) % 4]);
        }
        CHECK(n.games.score() == Score{{1, 2}, 2});
    }
}
void skipping_and_leaving() {
    for (int me : {0, 1}) {
        Night n({Rotation::RoundRobin, true});
        CHECK(n.end() == Next::Game);
        n.held.player[me].buttons = PAD_B;
        CHECK(n.end() == Next::Select && n.games.stage() == pool[1] && n.games.score().wins[0] == 2);
        // Without skip a held B says nothing until it is pressed on the results.
        Night slow({Rotation::Same});
        slow.held.player[me].buttons = PAD_B;
        slow.pads.read(slow.held);
        CHECK(slow.end() == Next::Results && slow.frame() == Next::None);
    }
}
void missing_controller() {
    for (int me : {0, 1}) {
        Night n({Rotation::RoundRobin, true});
        const auto kind = n.held.player[me].kind;
        n.held.player[me] = {};
        CHECK(n.end() == Next::Results && (me ? n.tap(PAD_A, 0) : n.tap(0, PAD_A)) == Next::None && n.games.stage() == pool[0]);
        n.held.player[me].kind = kind;
        CHECK(n.frame() == Next::None && n.tap(PAD_A, 0) == Next::Game && n.games.stage() == pool[1] && n.end() == Next::Game);
        // The one who is left can always go back.
        n.held.player[me] = {};
        CHECK(n.end() == Next::Results && (me ? n.tap(PAD_B, 0) : n.tap(0, PAD_B)) == Next::Select);
        CHECK(n.games.score().wins[0] == 3);
        MenuInput ghost;
        ghost.plugged[1 - me] = true;
        ghost.pressed[me] = MENU_CANCEL;
        CHECK(n.end() == Next::Results && n.games.tick(ghost) == Next::None);
    }
}
void competition() {
    // Friendly settings stay on through a set, and none of them applies in it.
    for (auto rotation : {Rotation::Same, Rotation::Random, Rotation::RoundRobin}) {
        const FriendlySettings settings{rotation, true};
        Night before(settings), set(settings, pool[2], 1, true), after(settings);
        CHECK(before.end() == Next::Game);
        for (int i = 0; i < 5; ++i) CHECK(set.end() == Next::Results && set.games.stage() == pool[2] && set.tap(PAD_A, 0) == Next::Select);
        set.held.player[0].buttons = PAD_B;
        CHECK(set.end() == Next::Results);
        CHECK(after.end() == Next::Game && after.games.score() == Score{{1, 0}, 0} && after.games.stage() == before.games.stage());
    }
}
void invalid_and_vanilla() {
    Night n({Rotation::RoundRobin, true});
    CHECK(n.end() == Next::Game);
    auto& g = n.games;
    const auto kept = [&] { return g.stage() == pool[1] && g.score() == Score{{1, 0}, 0}; };
    CHECK(!g.open({}, pool[0], {}, 1, false) && !g.open(pool, {}, {}, 1, false) && !g.open(pool, pick("arena", ""), {}, 1, false) && kept());
    CHECK(!g.open({pick("arena"), pick("")}, pool[0], {}, 1, false) && !g.open({pick("arena", "")}, pool[0], {}, 1, false) && kept());
    CHECK(!g.open(pool, pool[0], {Rotation(4)}, 1, false) && !g.open(pool, pool[0], {Rotation(-1)}, 1, false) && !g.open(pool, pool[0], {}, 1, false, Profile(2)) && kept());
    CHECK(g.open(pool, pool[0], {Rotation::RoundRobin, true}, 1, false, Profile::Vanilla) && g.stage() == StagePick{} && g.score() == Score{});
    CHECK(n.end() == Next::None && n.tap(PAD_A, 0) == Next::None && n.tap(0, PAD_B) == Next::None && g.score() == Score{});
}
} // namespace

int main() {
    return run_cases("friendlies", {{"results and rematch", results_and_rematch}, {"round robin", round_robin}, {"random rotation", random_rotation},
        {"ties and no contest", ties_and_no_contest}, {"skipping and leaving", skipping_and_leaving}, {"missing controller", missing_controller},
        {"competition", competition}, {"invalid settings and Vanilla", invalid_and_vanilla}});
}
