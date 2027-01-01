// SPDX-License-Identifier: GPL-3.0-or-later
// What a match gets from both players' options: taken once, kept through a lost controller and a rematch,
// and saved, reopened, discarded and reset on a temporary folder.
#include "../../game/presentation/host_files.h"
#include "../../game/presentation/screens.h"
#include "caller.h"
#include "cases.h"
#include <cstring>
#include <random>
#include <stdexcept>

using namespace caller;
using namespace os;
namespace {
namespace fs = std::filesystem;
struct Folder {
    fs::path path = fs::temp_directory_path() / ("s4-settings-" + std::to_string(std::random_device{}()));
    Folder() { if (!fs::create_directory(path)) throw std::runtime_error("test directory already exists"); }
    ~Folder() { fs::remove_all(path); }
    std::map<std::string, std::string> all() const {        // every file, to see that nothing else changed
        std::map<std::string, std::string> out;
        for (const auto& f : fs::recursive_directory_iterator(path)) if (f.is_regular_file()) out[f.path().filename().string()] = files::read(f.path());
        return out;
    }
};
// The real files, except for the names whose writes fail. It notes every call.
struct Disk final : OptionStore {
    FileOptions files;
    std::set<std::string> broken;
    std::vector<std::string> tried, written;
    int reads = 0;
    explicit Disk(const fs::path& profile) : files(profile) {}
    std::string load(const std::string& name) override { ++reads; return files.load(name); }
    bool save(const std::string& name, const std::string& text) override {
        tried.push_back(name);
        if (broken.contains(name) || !files.save(name, text)) return false;
        written.push_back(name);
        return true;
    }
};
// One start of the program, on the folder of the one before.
struct Run {
    Content content;
    Disk disk;
    Host host;
    explicit Run(const Folder& f, SessionSetup s = Host::named()) : disk(f.path / "legacy"), host(content, std::move(s), &disk) { CHECK(host.opened); }

    Menus& menus() { return host.menus; }
    Go tap(int port, uint32_t b) { return port ? host.tap(0, b) : host.tap(b, 0); }
    void enter(MainEntry e) {
        if (menus().place() == Place::Title) tap(0, PAD_A);
        for (int i = 0; i < ENTRIES && menus().focus() != e; ++i) tap(0, PAD_DOWN);
        tap(0, PAD_A);
    }
    void options() { enter(MainEntry::Options); CHECK(menus().place() == Place::Options); }
    void go(int port, const std::string& id) {
        for (int i = 0; i < OPTIONS && menus().options().view(port).id != id; ++i) tap(port, PAD_DOWN);
        CHECK(menus().options().view(port).id == id);
    }
    void set(int port, const std::string& id, int value) {
        go(port, id);
        for (int i = 0; i < 11 && menus().options().view(port).value != value; ++i) tap(port, PAD_RIGHT);
        CHECK(menus().options().value(port, id) == value);
    }
    MatchSettings now() const { return host.menus.options().snapshot().value_or(MatchSettings{}); }
    void launch(MainEntry e = MainEntry::Versus) {
        enter(e);
        CHECK(menus().place() == Place::Fighters);
        for (int i = 0; i < PORTS; ++i) if (!menus().fighters().view(i).confirmed) tap(i, PAD_A);
        tap(0, PAD_PLUS);
        CHECK(menus().place() == Place::Stages && !menus().match_settings());
        CHECK(tap(0, PAD_A) == (e == MainEntry::Practice ? Go::Practice : Go::Game));
    }
};
const char* const NAMES[] = {"AAA", "BBB"};
bool same(const Pad& a, const Pad& b) { return std::memcmp(&a, &b, sizeof a) == 0; }
// Two players with nothing in common, and a shared rule.
void two_players(Run& r, int one = 0) {
    const int two = 1 - one;
    r.set(one, "a", 1); r.set(one, "l", 2); r.set(one, "buffer", 3); r.set(one, "manual_landing", 1);
    r.set(two, "a", 3); r.set(two, "buffer", 7); r.set(two, "rumble", 0); r.set(two, "glide_toss", 1);
}
MatchSettings expected(int one = 0) {
    MatchSettings s;
    s.players[one] = {NAMES[0], {1, 1, 2, 3, 2, 5, 6, 7}, 3, true, true};
    s.players[1 - one] = {NAMES[1], {3, 1, 2, 3, 4, 5, 6, 7}, 7, false, false};
    s.cancel_switches = 4;
    return s;
}

void one_snapshot() {
    Folder f;
    Run r(f);
    CHECK(!r.menus().match_settings() && r.now().players[0] == PlayerSettings{"AAA"} && r.now().players[1] == PlayerSettings{"BBB"});
    r.options();
    two_players(r);
    CHECK(r.now() == expected() && f.all().empty());        // as they are now, saved or not
    r.tap(1, PAD_B);
    CHECK(f.all().size() == 3);
    r.launch();
    CHECK(r.host.settings == expected() && r.menus().match_settings() == expected());
    const auto& d = r.host.descriptor;
    CHECK(d.action_buffer[0] == 3 && d.action_buffer[1] == 7 && d.manual_l_cancel == 1 && d.cancel_switches == 4);
    const Pad raw{PadKind::GameCube, PAD_A | PAD_L | PAD_PLUS, .5f, -.25f, 1, 0, .4f, .9f};
    const auto p1 = r.host.game_pad(0, raw), p2 = r.host.game_pad(1, raw);
    CHECK(p1.buttons == (PAD_B | PAD_X | PAD_PLUS) && p1.left_trigger == 0 && p1.right_trigger == .9f && p1.left_x == .5f);
    CHECK(p2.buttons == (PAD_Y | PAD_L | PAD_PLUS) && p2.left_trigger == .4f && p2.right_trigger == .9f);
    for (int port : {-1, PORTS}) CHECK(same(r.host.game_pad(port, raw), raw));
    CHECK(r.host.rumble(0, raw) && !r.host.rumble(1, raw));
}
void lost_while_editing() {
    // Whoever is left goes on, and whatever the other one holds on the way back does nothing.
    for (int gone : {0, 1}) for (uint32_t b : {uint32_t(PAD_RIGHT), uint32_t(PAD_LEFT), uint32_t(PAD_DOWN), uint32_t(PAD_X), uint32_t(PAD_Y), uint32_t(PAD_B),
                                              uint32_t(PAD_PLUS), uint32_t(PAD_R), PAD_ZR | PAD_A, PAD_ZR | PAD_RIGHT}) {
        Folder f;
        Run r(f);
        const int here = 1 - gone;
        r.options();
        r.set(gone, "buffer", 4);
        r.set(here, "a", 2);
        auto& pad = r.host.held.player[gone];
        const auto kind = pad.kind;
        pad.buttons = PAD_RIGHT;                            // lost in the middle of an edit
        r.host.step();
        const auto edited = r.now();
        CHECK(edited.players[gone].buffer == 5);
        pad = {PadKind::None, PAD_RIGHT | PAD_B};           // a last report that was never cleared
        for (int i = 0; i < 40; ++i) CHECK(r.host.step() == Go::Stay);
        CHECK(r.now() == edited && r.menus().place() == Place::Options);
        r.set(here, "buffer", 2);
        CHECK(r.now().players[gone] == edited.players[gone] && r.now().players[here].buffer == 2);
        const auto before = r.now();
        const auto cursor = r.menus().options().view(gone);
        pad = {kind, b};
        for (int i = 0; i < 40; ++i) CHECK(r.host.step() == Go::Stay);
        CHECK(r.now() == before && r.menus().options().view(gone) == cursor && r.menus().place() == Place::Options && f.all().empty());
        // Let go and pressed again, it is a press like any other, and the edits are still there to take back.
        pad.buttons = 0;
        r.host.step();
        r.tap(gone, PAD_ZR | PAD_A);
        CHECK(r.now().players[gone].buffer == 0 && r.now().players[here] == before.players[here]);
        r.tap(here, PAD_B);
        Run again(f);
        CHECK(again.now().players[here] == before.players[here] && again.now().players[gone] == PlayerSettings{NAMES[gone]});
    }
}
void lost_and_left() {
    // The one who stays leaves the options. What the other one edited is saved under their own name.
    for (int gone : {0, 1}) {
        Folder f;
        Run r(f);
        r.options();
        r.set(gone, "buffer", 6);
        r.set(gone, "a", 5);
        const auto edited = r.now();
        const auto kind = r.host.held.player[gone].kind;
        r.host.held.player[gone] = {};
        r.host.step();
        r.tap(1 - gone, PAD_B);
        CHECK(r.menus().place() == Place::Main && r.now() == edited && f.all().size() == 1);
        r.host.held.player[gone] = {kind, PAD_B};           // would leave the main menu
        for (int i = 0; i < 5; ++i) CHECK(r.host.step() == Go::Stay);
        r.host.held.player[gone].buttons = 0;
        r.host.step();
        r.launch();
        CHECK(r.host.settings == edited);
        // A host that makes the empty seat a guest gets the edits back with the name, even if the disk took none.
        Folder full;
        Run g(full);
        CHECK(files::write(full.path / "legacy", "a file where the folder should be"));
        g.options();
        g.set(gone, "buffer", 9);
        g.tap(1 - gone, PAD_B);
        CHECK(g.menus().options().save_failed());
        CHECK(g.menus().fighters().set_tag(gone, ""));
        g.options();
        CHECK(g.now().players[gone] == PlayerSettings{} && g.now().players[1 - gone] == PlayerSettings{NAMES[1 - gone]});
        CHECK(g.menus().fighters().set_tag(gone, NAMES[gone]));
        g.host.step();
        CHECK(g.now().players[gone].buffer == 9 && g.now().players[gone].tag == NAMES[gone]);
        CHECK(fs::remove(full.path / "legacy"));
        g.tap(1 - gone, PAD_B);
        CHECK(!g.menus().options().save_failed() && Run(full).now().players[gone].buffer == 9);
    }
}
void lost_in_a_match() {
    for (int gone : {0, 1}) {
        Folder f;
        auto s = Host::named();
        s.friendlies.rotation = Rotation::Same;
        Run r(f, s);
        r.options();
        two_players(r);
        r.tap(0, PAD_B);
        r.launch();
        const Pad stale{PadKind::None, PAD_A | PAD_L, 1, -1, .5f, .5f, .8f, .8f};
        const Pad held{r.host.held.player[gone].kind, PAD_A}, other{PadKind::Pro, PAD_A};
        const auto before = r.host.game_pad(1 - gone, other);
        CHECK(same(r.host.game_pad(gone, stale), Pad{}) && !r.host.rumble(gone, stale));
        CHECK(same(r.host.game_pad(1 - gone, other), before));
        CHECK(r.host.game_pad(gone, held).buttons == (gone ? PAD_Y : PAD_B));       // back, with their own buttons
        CHECK(r.menus().match_settings() == expected());
        // Lost at the end. The rematch waits for them and plays with the same settings.
        const auto kind = r.host.held.player[gone].kind;
        r.host.held.player[gone] = {};
        CHECK(r.host.finish(Outcome::Tie) == Go::Moved && r.menus().match_settings() == expected());
        CHECK(r.tap(1 - gone, PAD_A) == Go::Stay);
        r.host.held.player[gone] = {kind, PAD_A};
        for (int i = 0; i < 5; ++i) CHECK(r.host.step() == Go::Stay);
        r.host.held.player[gone].buttons = 0;
        r.host.step();
        CHECK(r.tap(gone, PAD_A) == Go::Game && r.host.settings == expected());
    }
}
void kept_for_the_match() {
    Folder f;
    auto s = Host::named();
    s.friendlies.rotation = Rotation::Same;
    Run r(f, s);
    r.options();
    two_players(r);
    r.tap(0, PAD_B);
    r.launch();
    // Whatever the host does to the menus meanwhile, this match and its rematches stay as they were agreed.
    CHECK(r.menus().fighters().set_tag(1, "New") && r.menus().options().bind_players({"AAA", "New"}));
    CHECK(r.now() != expected() && r.menus().match_settings() == expected());
    CHECK(r.host.game_pad(1, {PadKind::Pro, PAD_A}).buttons == PAD_Y);
    CHECK(r.host.finish(Outcome::PlayerOne) == Go::Moved && r.tap(0, PAD_A) == Go::Game && r.host.settings == expected());
    CHECK(r.host.finish(Outcome::PlayerOne) == Go::Moved);
    r.tap(0, PAD_B);
    CHECK(r.menus().place() == Place::Fighters && !r.menus().match_settings());
    r.tap(0, PAD_PLUS);
    CHECK(r.tap(0, PAD_A) == Go::Game && r.host.settings && r.host.settings->players[1] == PlayerSettings{"New"});
    CHECK(r.host.settings->players[0] == expected().players[0] && r.host.descriptor.action_buffer[1] == 0);
}
void practice_and_replays() {
    Folder f;
    Run r(f);
    r.options();
    two_players(r);
    r.tap(0, PAD_B);
    r.launch(MainEntry::Practice);
    CHECK(r.host.settings == expected() && r.menus().match_settings() == expected());
    CHECK(r.host.finish(Outcome::NoContest) == Go::Moved && !r.menus().match_settings());
    while (r.menus().place() != Place::Main) r.tap(0, PAD_B);
    r.launch();
    CHECK(r.host.finish(Outcome::Tie) == Go::Moved);
    while (r.menus().place() != Place::Main) r.tap(0, PAD_B);
    r.enter(MainEntry::Replays);
    CHECK(r.tap(0, PAD_A) == Go::Replay && !r.menus().match_settings() && !r.host.settings);
    const Pad recorded{PadKind::Pro, PAD_A};
    CHECK(same(r.host.game_pad(0, recorded), recorded));    // it was mapped before it was recorded
}
void save_reopen_discard_reset() {
    for (int one : {0, 1}) {
        Folder f;
        auto s = Host::named();
        if (one) std::swap(s.names[0], s.names[1]);
        {
            Run r(f, s);
            r.options();
            two_players(r, one);
            r.tap(one, PAD_B);
            CHECK(!r.menus().options().save_failed());
        }
        const auto saved = f.all();
        CHECK(saved.size() == 3);
        {
            // Both edit again, and only one of them takes it back.
            Run r(f, s);
            CHECK(r.now() == expected(one));
            r.options();
            r.set(one, "buffer", 8); r.set(one, "rumble", 0); r.set(1 - one, "buffer", 1);
            CHECK(f.all() == saved);
            r.tap(one, PAD_ZR | PAD_A);
            auto want = expected(one);
            want.players[1 - one].buffer = 1;
            CHECK(r.now() == want);
            r.tap(1 - one, PAD_ZR | PAD_A);
            CHECK(r.now() == expected(one));
            r.tap(one, PAD_B);
            CHECK(f.all() == saved);
            r.options();
            r.set(one, "a", 7);                             // and the program ends without leaving the options
        }
        {
            // On the other ports, the settings go with the names.
            auto other = s;
            std::swap(other.names[0], other.names[1]);
            CHECK(f.all() == saved && Run(f, other).now() == expected(1 - one));
            Run r(f, s);
            CHECK(r.now() == expected(one));
            r.options();
            r.go(one, "a");
            r.tap(one, PAD_Y);                              // one page of one player
            auto want = expected(one);
            want.players[one].buttons = PlayerSettings{}.buttons;
            CHECK(r.now() == want);
            r.go(one, "buffer");
            r.tap(one, PAD_Y);
            want.players[one] = {NAMES[0]};
            CHECK(r.now() == want);
            r.tap(1 - one, PAD_B);
        }
        auto want = expected(one);
        want.players[one] = {NAMES[0]};
        CHECK(Run(f, s).now() == want);
        // A guest starts from the standard settings and leaves nothing behind.
        const auto before = f.all();
        s.names[one].clear();
        Run guest(f, s);
        CHECK(guest.now().players[one] == PlayerSettings{} && guest.now().players[1 - one] == want.players[1 - one]);
        guest.options();
        guest.set(one, "buffer", 5);
        guest.tap(one, PAD_B);
        CHECK(guest.now().players[one].buffer == 5 && f.all() == before);
    }
}
void one_disk_error() {
    // One player's file cannot be written. Both still play with what they see, and only the other one is saved.
    for (int bad : {0, 1}) {
        Folder f;
        const auto block = f.path / "legacy/options" / (files::safe(NAMES[bad]) + ".new");
        CHECK(fs::create_directories(block));
        Run r(f);
        r.options();
        r.set(bad, "buffer", 4); r.set(1 - bad, "buffer", 6);
        r.tap(0, PAD_B);
        CHECK(r.menus().options().save_failed() && f.all().size() == 1);
        r.launch();
        CHECK(r.host.settings && r.host.settings->players[bad].buffer == 4 && r.host.settings->players[1 - bad].buffer == 6);
        CHECK(fs::remove(block) && r.menus().options().save());
        CHECK(Run(f).now() == *r.host.settings);
    }
}
// What the warning says now, or nothing. It is the same in the model, the snapshot and the sprites, and names no tag.
std::string warning(Run& r) {
    const auto p = preview(r.menus());
    std::string first, who;
    for (const auto& s : other_screen(p, {})) {
        if (s.kind != Sprite::Text) continue;
        if (s.id.starts_with("Options not saved.")) first = s.id;
        if (s.id.starts_with("Not saved: ")) who = s.id.substr(11);
    }
    CHECK(first.empty() == who.empty() && p.options_save_failed == !who.empty() && p.unsaved.any() == !who.empty());
    CHECK(r.menus().options().save_failed() == !who.empty());
    for (const char* name : NAMES) CHECK(who.find(name) == std::string::npos);
    return who;
}
// Both tags have files, both players edit, and only the second tag's write fails.
std::map<std::string, std::string> second_write_fails(const Folder& f, Run& r, bool first_time) {
    r.options();
    if (!first_time) {
        two_players(r);
        r.tap(0, PAD_B);
        r.options();
    }
    const auto before = f.all();
    r.disk.tried.clear(); r.disk.written.clear();
    r.disk.broken = {"BBB"};
    r.set(0, "buffer", 5); r.set(1, "buffer", 2);
    CHECK(warning(r).empty());                              // an edit alone is no failure
    r.tap(1, PAD_B);
    const auto after = f.all();
    CHECK(r.menus().place() == Place::Main && warning(r) == "P2" && r.disk.written == std::vector<std::string>{"AAA"});
    const auto mine = files::safe("AAA"), other = files::safe("BBB");
    CHECK(after.at(mine) != (first_time ? "" : before.at(mine)) && after.contains(other) == !first_time);
    if (!first_time) CHECK(after.at(other) == before.at(other) && after.at(files::safe("rules")) == before.at(files::safe("rules")));
    r.disk.tried.clear(); r.disk.written.clear();
    return after;
}
void second_tag_not_written() {
    enum End { Retry, Discard, Reset, Quit };
    for (bool first_time : {false, true}) for (End end : {Retry, Discard, Reset, Quit}) {
        Folder f;
        PlayerSettings failed;
        {
            Run r(f);
            const auto saved = second_write_fails(f, r, first_time);
            r.options();
            CHECK(warning(r) == "P2");
            failed = r.now().players[1];
            const auto kept = r.now().players[0];
            CHECK(failed.buffer == 2 && kept.buffer == 5);

            // The tags change seats, and the warning goes with the second one.
            r.tap(0, PAD_PLUS);
            CHECK(warning(r) == "P2");
            r.tap(1, PAD_PLUS);
            CHECK(warning(r) == "another tag" && r.now().players[1] == kept);
            r.tap(0, PAD_PLUS);
            CHECK(warning(r) == "P1" && r.now().players[0] == failed && r.now().players[1] == kept);

            // Player two is lost in the middle of a press and comes back with other buttons down.
            auto& pad = r.host.held.player[1];
            const auto kind = pad.kind;
            for (uint32_t b : {uint32_t(PAD_B), uint32_t(PAD_PLUS), uint32_t(PAD_Y), PAD_ZR | PAD_A}) {
                pad = {PadKind::None, b};
                for (int i = 0; i < 3; ++i) CHECK(r.host.step() == Go::Stay);
                CHECK(warning(r) == "P1");
                pad = {kind, b};
                for (int i = 0; i < 30; ++i) CHECK(r.host.step() == Go::Stay);
                pad.buttons = 0;
                CHECK(r.host.step() == Go::Stay);
            }
            CHECK(warning(r) == "P1" && r.now().players[0] == failed && r.now().players[1] == kept);
            CHECK(r.disk.tried.empty() && f.all() == saved);

            // Still no luck. Only the tag that failed is tried, whoever presses B.
            r.tap(1, PAD_B);
            CHECK(r.menus().place() == Place::Main && warning(r) == "P1" && f.all() == saved);
            CHECK(r.disk.tried == std::vector<std::string>{"BBB"} && r.disk.written.empty());
            r.options();
            CHECK(warning(r) == "P1" && r.now().players[0] == failed && r.now().players[1] == kept);
            if (end == Quit) continue;

            r.disk.broken.clear();
            r.disk.tried.clear();
            r.go(0, "buffer");
            if (end == Discard) {
                r.tap(1, PAD_ZR | PAD_A);                   // the other seat has nothing to take back
                CHECK(warning(r) == "P1" && r.now().players[1] == kept);
                r.tap(0, PAD_ZR | PAD_A);
                CHECK(warning(r).empty() && r.now().players[0].buffer == (first_time ? 0 : 7));
            } else if (end == Reset) {
                r.tap(0, PAD_Y);                            // the whole Assist page
                CHECK(r.now().players[0].buffer == 0 && r.now().players[0].rumble);
                CHECK(warning(r) == (first_time ? "" : "P1"));      // the standard is what a new tag has
            }
            const auto shown = r.now();
            r.tap(0, PAD_B);
            CHECK(warning(r).empty() && r.now() == shown);
            auto want = saved;
            if (end == Retry || (end == Reset && !first_time)) {
                CHECK(r.disk.written == std::vector<std::string>{"BBB"});
                want[files::safe("BBB")] = f.all()[files::safe("BBB")];
            } else CHECK(r.disk.tried.empty());
            CHECK(f.all() == want);                         // the first tag's file is as its own save left it
        }
        const auto again = Run(f).now();
        CHECK(again.players[0].buffer == 5);
        CHECK(again.players[1].buffer == (end == Retry ? 2 : end == Reset || first_time ? 0 : 7));
        if (end == Retry) CHECK(again.players[1] == failed);
    }
}
void rules_not_written() {
    // The shared page fails on its own, and then together with a player.
    Folder f;
    Run r(f);
    r.options();
    r.disk.broken = {"rules"};
    r.set(1, "buffer", 3); r.set(0, "jump_grab", 1);
    r.tap(0, PAD_B);
    CHECK(warning(r) == "rules" && r.disk.written == std::vector<std::string>{"BBB"});
    r.options();
    for (int port : {0, 1, 0}) { r.tap(port, PAD_PLUS); CHECK(warning(r) == "rules"); }     // they belong to no tag
    for (int port : {0, 1, 0, 1}) r.tap(port, PAD_PLUS);        // and back, each through guest
    CHECK(r.now().players[0].tag == "AAA" && r.now().players[1].tag == "BBB");
    r.disk.broken = {"rules", "AAA", "BBB"};
    r.set(0, "buffer", 1); r.set(1, "buffer", 4);
    CHECK(warning(r) == "rules");
    r.tap(1, PAD_B);
    CHECK(warning(r) == "P1, P2, rules");
    r.options();
    r.go(0, "jump_grab");
    r.tap(0, PAD_ZR | PAD_A);
    CHECK(warning(r) == "P1, P2" && r.now().cancel_switches == 0);
    r.disk.broken = {"AAA"};
    r.tap(1, PAD_B);
    CHECK(warning(r) == "P1");
}
void tags_changed_by_the_host() {
    // On the main menu too, before Options opens again and takes the new seats.
    Folder f;
    Run r(f);
    second_write_fails(f, r, false);
    auto& select = r.menus().fighters();
    CHECK(select.set_tag(1, "") && warning(r) == "another tag");
    CHECK(select.set_tag(0, "BBB") && warning(r) == "P1");
    CHECK(select.set_tag(1, "AAA") && warning(r) == "P1");
    r.options();
    CHECK(warning(r) == "P1" && r.now().players[0].buffer == 2 && r.now().players[1].buffer == 5);
    r.disk.broken.clear();
    r.tap(1, PAD_B);
    CHECK(warning(r).empty() && r.disk.written == std::vector<std::string>{"BBB"});
    r.launch();
    CHECK(r.host.settings && r.host.settings->players[0].buffer == 2 && r.host.settings->players[1].buffer == 5);
}
void vanilla() {
    Folder f;
    auto s = Host::named();
    s.profile = Profile::Vanilla;
    const auto stock = [&] {
        Run r(f, s);
        for (uint32_t b = 1; b <= PAD_STICK_R; b <<= 1) for (int port : {0, 1}) CHECK(r.tap(port, b) == Go::Stay);
        CHECK(!r.menus().match_settings() && !r.menus().options().snapshot() && !r.host.settings && r.menus().options().save());
        const Pad pad{PadKind::GameCube, PAD_A | PAD_L, .3f, -.2f, .1f, 0, .5f, .7f};
        for (int port : {0, 1}) CHECK(same(r.host.game_pad(port, pad), pad) && r.host.rumble(port, pad));
        CHECK(r.content.all_calls() == 0 && r.disk.reads == 0 && r.disk.tried.empty());
        CHECK(warning(r).empty() && preview(r.menus()) == Preview{});
    };
    stock();
    CHECK(f.all().empty() && !fs::exists(f.path / "legacy"));
    {
        Run r(f);
        r.options();
        two_players(r);
        r.tap(0, PAD_B);
    }
    const auto saved = f.all();
    CHECK(saved.size() == 3);
    stock();
    CHECK(f.all() == saved);
    // A snapshot from a Legacy session does not touch a Vanilla descriptor either.
    mu_net::SessionDescriptor d;
    d.profile = Profile::Vanilla;
    d.action_buffer[0] = 3; d.manual_l_cancel = 2; d.cancel_switches = 9;
    CHECK(!expected().apply(d) && d.action_buffer[0] == 3 && d.action_buffer[1] == 0 && d.manual_l_cancel == 2 && d.cancel_switches == 9);
}
} // namespace

int main() {
    return run_cases("settings", {{"one snapshot for both seats", one_snapshot}, {"controller lost while editing", lost_while_editing},
        {"controller lost and options left", lost_and_left}, {"controller lost in a match", lost_in_a_match},
        {"kept for the match and its rematches", kept_for_the_match}, {"practice and replays", practice_and_replays},
        {"save, reopen, discard and reset", save_reopen_discard_reset}, {"one disk error", one_disk_error},
        {"second tag not written", second_tag_not_written}, {"rules not written", rules_not_written},
        {"tags changed by the host", tags_changed_by_the_host}, {"Vanilla", vanilla}});
}
