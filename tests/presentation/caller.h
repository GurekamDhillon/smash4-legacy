// SPDX-License-Identifier: GPL-3.0-or-later
// The smallest host and renderer around the real menus, with made-up content. Start here to connect the real ones.
#pragma once
#include "../../game/presentation/preview.h"
#include "synthetic.h"
#include <set>

namespace caller {
using namespace presentation;

// Content and saves in memory. They count every call, so a test can see that nothing was read.
struct Content final : StageCatalog, OptionStore, ReplayStore {
    synthetic::Catalog fighters;
    std::vector<Stage> list;
    std::map<std::string, std::string> settings, games;
    int calls = 0;
    bool full = false;                                      // the disk
    Content() {
        const auto one = [](const char* n) { return Field{n, 1}; };
        const Geometry g{{one("floor")}, {one("ledge")}, {one("1x"), one("1y"), one("2x"), one("2y")}, {one("box")}, {one("l"), one("r"), one("t"), one("b")}};
        for (const std::string id : {"arena", "harbor"}) list.push_back({id, id + "-picture", g, {{"alt1", id + "-alt1-picture", g}}});
    }
    std::vector<Stage> stages() override { ++calls; return list; }
    std::string load(const std::string& n) override { ++calls; return settings.contains(n) ? settings[n] : ""; }
    bool save(const std::string& n, const std::string& t) override { ++calls; if (!full) settings[n] = t; return !full; }
    std::vector<std::string> names() override { ++calls; std::vector<std::string> n; for (const auto& g : games) n.push_back(g.first); return n; }
    std::optional<std::string> read(const std::string& n) override { ++calls; if (!games.contains(n)) return {}; return games[n]; }
    bool write(const std::string& n, const std::string& d) override { ++calls; return !full && games.emplace(n, d).second; }
    Sources sources() { return {fighters, *this, *this, *this}; }
    int all_calls() const { return calls + fighters.reads + fighters.writes; }
};

// A snapshot in one line, for a log or a test.
inline std::string line(const Preview& p) {
    static constexpr const char* places[] = {"Closed", "Title", "Main", "Options", "Replays", "Fighters", "Stages", "Play", "Results"};
    static constexpr const char* entries[] = {"versus", "practice", "options", "replays"};
    const auto panel = [](const PlayerPanel& v) {
        const auto who = "P" + std::to_string(v.port + 1) + (v.tag.empty() ? "" : " " + v.tag);
        return v.state == PlayerPanel::Absent ? who + " absent" : who + " " + v.fighter + "/" + v.outfit.id + (v.state == PlayerPanel::Ready ? " ready" : "");
    };
    std::string out = places[int(p.place)];
    if (p.entry) out += std::string(" ") + entries[int(*p.entry)];
    if (p.place == Place::Fighters) out += ": " + panel(p.players[0]) + ", " + panel(p.players[1]);
    if (p.place == Place::Options) out += ": P1 " + p.options[0].id + " " + std::to_string(p.options[0].value) + ", P2 " + p.options[1].id + " " + std::to_string(p.options[1].value);
    if (p.stage.state == StagePanel::AnyStage) out += ": any stage";
    else if (p.stage.state != StagePanel::Closed) out += ": " + p.stage.pick.stage + "/" + (p.stage.pick.variant.empty() ? "any look" : p.stage.pick.variant);
    if (p.place == Place::Replays) out += ": " + (p.replays.empty() ? "none" : p.replays[size_t(p.replay)].id);
    if (p.playing == Go::Replay) out += " a replay";
    if (p.playing == Go::Practice) out += " practice";
    if (p.match) out += ": " + panel(p.match->players[0]) + ", " + panel(p.match->players[1]) + " on " + p.match->stage.stage + "/" + p.match->stage.variant;
    if (p.score) out += ", " + std::to_string(p.score->wins[0]) + " to " + std::to_string(p.score->wins[1]);
    return out;
}

// Draws only what changed. An outfit's two pictures appear together or not at all.
struct Renderer {
    std::set<std::string> pictures;                         // those that can be loaded. Empty means every one
    std::vector<std::string> log;
    std::array<std::pair<std::string, std::string>, PORTS> panels;      // the portrait and stock on the screen
    std::array<bool, PORTS> unavailable{};
    std::optional<Preview> last;
    bool have(const std::string& id) const { return pictures.empty() || pictures.contains(id); }
    void draw(const Preview& p) {
        if (last == p) return;
        for (int i = 0; i < PORTS; ++i) {
            const auto& v = p.players[i];
            const bool whole = v.outfit.complete() && have(v.outfit.portrait) && have(v.outfit.stock);
            unavailable[i] = v.state != PlayerPanel::Absent && !whole;
            panels[i] = whole ? std::pair{v.outfit.portrait, v.outfit.stock} : std::pair<std::string, std::string>{};
        }
        const auto text = line(p);
        if (log.empty() || log.back() != text) log.push_back(text);
        last = p;
    }
};

struct Host {
    Content& content;
    Menus menus;
    Renderer renderer;
    SessionSetup setup;
    driver::Pads held{{{os::PadKind::GameCube}, {os::PadKind::Pro}}};
    mu_net::SessionDescriptor descriptor;                   // of the game that runs
    std::optional<Match> match;
    std::optional<MatchSettings> settings;                  // of the same game. Nothing in Vanilla or a replay
    std::optional<Recording> replay;
    int started = 0, ended = 0;
    bool opened;

    // The settings can live somewhere else, such as FileOptions on a real folder.
    explicit Host(Content& from, SessionSetup session = named(), OptionStore* disk = nullptr) : content(from), setup(std::move(session)) {
        opened = menus.open({content.fighters, content, disk ? *disk : content, content}, setup);
        step();
    }
    static SessionSetup named() {
        SessionSetup s;
        s.build = "build 1";
        s.names = {"AAA", "BBB"};
        s.seed = 7;
        return s;
    }
    // One frame of the menus. While a game runs the pads are the game's.
    Go step() {
        const Go go = menus.frame(held);
        follow(go);
        return go;
    }
    // The game is over. Once per start.
    Go finish(Outcome outcome) {
        ++ended;
        const Go go = menus.ended(outcome, held, {"", "settings", {held, held}, 5});
        follow(go);
        return go;
    }
    void follow(Go go) {
        const auto now = preview(menus);
        if (go == Go::Game || go == Go::Practice || go == Go::Replay) {
            ++started;
            match = now.match;
            replay = go == Go::Replay ? menus.replays().pick() : std::nullopt;
            descriptor = {};
            descriptor.profile = setup.profile;
            settings = menus.match_settings();              // a replay brings its own
            if (settings) settings->apply(descriptor);
        }
        renderer.draw(now);
    }
    // What the game gets, from a local pad in a match, once and before it is packed.
    os::Pad game_pad(int port, const os::Pad& pad) const { return settings ? settings->remap(port, pad) : pad; }
    // Whether the game's own rumble goes on to that controller.
    bool rumble(int port, const os::Pad& pad) const {
        return pad.kind != os::PadKind::None && (!settings || settings->players[port].rumble);
    }

    // For tests: press, hold for some frames, and let go.
    Go tap(uint32_t one, uint32_t two) {
        held.player[0].buttons = one; held.player[1].buttons = two;
        const Go go = step();
        for (int i = 0; i < 3; ++i) step();
        held.player[0].buttons = held.player[1].buttons = 0;
        step();
        return go;
    }
};
} // namespace caller
