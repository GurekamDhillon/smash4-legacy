// SPDX-License-Identifier: GPL-3.0-or-later
// Made-up games saved to a folder in memory, damaged in every byte, and played back.
#include "../../game/presentation/replays.h"
#include "cases.h"
#include <cstring>
#include <map>

using namespace presentation;
using namespace os;
namespace {
struct Folder final : ReplayStore {
    std::map<std::string, std::string> files;
    int calls = 0;
    bool full = false;
    std::vector<std::string> names() override { ++calls; std::vector<std::string> n; for (const auto& f : files) n.push_back(f.first); return n; }
    std::optional<std::string> read(const std::string& name) override { ++calls; if (!files.contains(name)) return {}; return files[name]; }
    bool write(const std::string& name, const std::string& data) override {
        ++calls;
        CHECK(!files.contains(name));              // never over an earlier game
        if (!full) files[name] = data;
        return !full;
    }
};
bool equal(const driver::Pads& a, const driver::Pads& b) { return std::memcmp(&a, &b, sizeof a) == 0; }
bool equal(const Recording& a, const Recording& b) {
    return a.build == b.build && a.settings == b.settings && a.end == b.end &&
           std::equal(a.pads.begin(), a.pads.end(), b.pads.begin(), b.pads.end(), [](const auto& x, const auto& y) { return equal(x, y); });
}
Recording game(int number, int frames = 20) {
    Recording r{"build 1", std::string("stage\0and rules", 15) + std::to_string(number), {}, 0xFEDCBA9876543210ull + uint64_t(number)};
    for (int i = 0; i < frames; ++i)
        r.pads.push_back({{{PadKind::GameCube, uint32_t(i * 37 + number) & 0x1FFFF, float(i % 9 - 4) / 100.f, -1, 1, 0, .25f, 1}, {i % 7 ? PadKind::Pro : PadKind::None}}});
    return r;
}
struct Session {
    Folder folder;
    Replays replays;
    MenuPads pads;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};
    explicit Session(bool autosave = true) { restart(autosave); }
    void restart(bool autosave = true, const char* build = "build 1") {
        CHECK(replays.open(folder, build, autosave));
        replays.refresh();
        pads.read(held);
    }
    Event press(int port, uint32_t b) {
        held.player[port].buttons = b;
        const auto e = replays.tick(pads.read(held));
        held.player[port].buttons = 0;
        CHECK(replays.tick(pads.read(held)) == Event::None);
        return e;
    }
};

void autosave_and_previous() {
    for (int me : {0, 1}) {
        Session s;
        for (int i = 1; i <= 3; ++i) CHECK(s.replays.finished(game(i)) == Kept::Saved && s.folder.files.size() == size_t(i));
        CHECK(s.replays.save_previous() == Kept::Saved && s.folder.files.size() == 3);
        s.replays.autosave(false);
        CHECK(s.replays.finished(game(4)) == Kept::Memory && s.replays.finished(game(5)) == Kept::Memory && s.folder.files.size() == 3);
        CHECK(s.press(me, PAD_X) == Event::Preview && s.folder.files.size() == 4 && s.press(me, PAD_X) == Event::None && s.folder.files.size() == 4);
        const auto saved = replay_file::read(s.folder.files["replay-000004"]);
        CHECK(saved && equal(*saved, game(5)) && s.replays.list().size() == 4 && s.replays.list()[0].id == "replay-000004");
        Session none(false);
        CHECK(none.replays.save_previous() == Kept::Nothing && none.press(me, PAD_X) == Event::None && none.press(me, PAD_A) == Event::None && none.folder.files.empty());
    }
    // Numbers go on after the highest, past gaps, other files and six digits.
    Session s;
    for (const char* name : {"replay-000007", "replay-x", "replay-", "notes", "replay-9999999999999999999", "replay-12a"}) s.folder.files[name] = "";
    CHECK(s.replays.finished(game(1)) == Kept::Saved && s.folder.files.contains("replay-000008"));
    s.folder.files["replay-999999"] = "";
    CHECK(s.replays.finished(game(1)) == Kept::Saved && s.folder.files.contains("replay-1000000"));
    // Never emit a name beyond the reader's 18-digit limit or overwrite a previous save.
    s.folder.files["replay-999999999999999999"] = "last";
    s.folder.files["replay-1000000000000000000"] = "existing";
    const auto before = s.folder.files;
    CHECK(s.replays.finished(game(5)) == Kept::Failed && s.folder.files == before);
    s.folder.files.erase("replay-999999999999999999");
    CHECK(s.replays.save_previous() == Kept::Saved && s.folder.files.contains("replay-1000001"));
}
void storage_that_fails() {
    Session s;
    CHECK(s.replays.finished(game(1)) == Kept::Saved);
    s.folder.full = true;
    CHECK(s.replays.finished(game(2)) == Kept::Failed && s.replays.save_previous() == Kept::Failed && s.press(0, PAD_X) == Event::None && s.folder.files.size() == 1);
    s.folder.full = false;
    CHECK(s.press(0, PAD_X) == Event::Preview && s.folder.files.size() == 2 && equal(*replay_file::read(s.folder.files["replay-000002"]), game(2)));
    // A game that cannot be written does not take the place of the one before.
    s.replays.autosave(false);
    CHECK(s.replays.finished(game(3)) == Kept::Memory);
    auto bad = game(4);
    bad.pads[5].player[0].left_x = 2;
    CHECK(s.replays.finished(bad) == Kept::Failed && s.replays.finished(game(4, 0)) == Kept::Failed);
    CHECK(s.replays.save_previous() == Kept::Saved && equal(*replay_file::read(s.folder.files["replay-000003"]), game(3)));
}
void selection_after_restart() {
    for (int me : {0, 1}) {
        Session s;
        for (int i = 1; i <= 3; ++i) s.replays.finished(game(i, 10 * i));
        s.restart();
        const auto& list = s.replays.list();
        CHECK(list.size() == 3 && s.replays.focus() == 0 && !s.replays.pick());
        for (int i = 0; i < 3; ++i) CHECK(list[size_t(i)].id == "replay-00000" + std::to_string(3 - i) && list[size_t(i)].state == Playable::Ready && list[size_t(i)].frames == uint32_t(30 - 10 * i));
        for (int i : {1, 2, 0}) CHECK(s.press(me, PAD_DOWN) == Event::Preview && s.replays.focus() == i);
        for (int i : {2, 1}) CHECK(s.press(me, PAD_UP) == Event::Preview && s.replays.focus() == i);
        CHECK(s.press(me, PAD_A) == Event::Confirm && equal(*s.replays.pick(), game(2, 20)) && s.press(me, PAD_B) == Event::Back);
        CHECK(s.press(me, PAD_A | PAD_B) == Event::None && s.press(me, PAD_LEFT) == Event::None);
        // Reading the folder again starts at the newest. With one file there is nowhere to go.
        s.folder.files.erase("replay-000001");
        s.replays.refresh();
        CHECK(list.size() == 2 && s.replays.focus() == 0 && s.press(me, PAD_DOWN) == Event::Preview && s.replays.focus() == 1);
        s.folder.files.erase("replay-000003");
        s.replays.refresh();
        CHECK(list.size() == 1 && s.press(me, PAD_DOWN) == Event::None && s.press(me, PAD_UP) == Event::None && list[0].id == "replay-000002");
        // Whatever build the host wrote in it, the file has the one that is running.
        auto other = game(9);
        other.build = "something";
        CHECK(s.replays.finished(other) == Kept::Saved);
        s.replays.refresh();
        CHECK(s.press(me, PAD_A) == Event::Confirm && equal(*s.replays.pick(), game(9)));
    }
}
void missing_corrupt_and_incompatible() {
    Session s;
    for (int i = 1; i <= 4; ++i) s.replays.finished(game(i));
    s.folder.files["replay-000002"][40] ^= 1;
    s.restart();
    const auto states = [&](Playable a, Playable b, Playable c, Playable d) {
        const auto& l = s.replays.list();
        return l.size() == 4 && l[0].state == a && l[1].state == b && l[2].state == c && l[3].state == d;
    };
    CHECK(states(Playable::Ready, Playable::Ready, Playable::Corrupt, Playable::Ready) && s.replays.list()[2].frames == 0);
    CHECK(s.press(0, PAD_A) == Event::Confirm);
    // Gone or damaged after it was listed: the list says so, and the earlier pick stays.
    s.folder.files.erase("replay-000003");
    CHECK(s.press(0, PAD_DOWN) == Event::Preview && s.press(0, PAD_A) == Event::Preview && s.replays.list()[1].frames == 0 && states(Playable::Ready, Playable::Missing, Playable::Corrupt, Playable::Ready));
    CHECK(s.press(0, PAD_A) == Event::None && s.press(0, PAD_DOWN) == Event::Preview && s.press(0, PAD_A) == Event::None && equal(*s.replays.pick(), game(4)));
    // Another build reads them and plays none.
    s.restart(true, "build 2");
    CHECK(s.replays.list().size() == 3 && s.replays.list()[0].state == Playable::OtherBuild && s.replays.list()[0].frames == 20 && s.press(0, PAD_A) == Event::None && !s.replays.pick());

    // Every byte changed, every length short, and more at the end.
    const auto good = replay_file::write(game(1, 6));
    CHECK(replay_file::read(good).has_value());
    for (size_t i = 0; i < good.size(); ++i) {
        auto changed = good;
        changed[i] = char(changed[i] ^ (1 << (i % 8)));
        CHECK(!replay_file::read(changed) && !replay_file::read(good.substr(0, i)));
    }
    CHECK(!replay_file::read(good + "x") && !replay_file::read(good + good));
    // Wrong lengths with a sum that fits, so the sum is not what stops them.
    const auto resum = [](std::string d) {
        d.resize(d.size() - 8);
        replay_file::number(d, replay_file::sum(d, d.size()), 8);
        return d;
    };
    CHECK(replay_file::read(resum(good)).has_value());
    const size_t build = 12, settings = build + 4 + 7, frames = settings + 4 + 16;
    for (size_t at : {build, settings, frames}) for (uint32_t v : {0u, 1u, 5u, 8u, 200u, 65537u, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
        auto d = good;
        for (int i = 0; i < 4; ++i) d[at + size_t(i)] = char(v >> (8 * i));
        const auto r = replay_file::read(resum(d));
        CHECK(!r);
    }
    for (size_t i = 0; i < good.size() - 8; ++i) CHECK(!replay_file::read(resum(good.substr(0, i) + "12345678")));
    auto none = good.substr(0, frames);
    replay_file::number(none, 0, 4);
    replay_file::number(none, 1, 8);
    replay_file::number(none, 0, 8);
    CHECK(!replay_file::read(resum(none)));                    // no frames at all
    auto pad = good;
    for (int i = 0; i < 8; ++i) pad[frames + 4 + size_t(i)] = char(255);
    CHECK(!replay_file::read(resum(pad)));
    auto large = game(1);
    large.settings.assign(65536, 's');
    CHECK(replay_file::read(replay_file::write(large)).has_value());
    large.settings += 's';
    CHECK(replay_file::write(large).empty());
    large.settings.clear();
    large.build.assign(65537, 'b');
    CHECK(replay_file::write(large).empty());
    CHECK(replay_file::write(game(1, 216000)).size() > 3000000 && replay_file::write(game(1, 216001)).empty());
}
// The toy game: its end depends on the settings and on every pad.
uint64_t play(const std::string& settings, const std::vector<driver::Pads>& pads) {
    uint64_t h = replay_file::sum(settings, settings.size());
    for (const auto& p : pads) for (const auto& q : p.player) h = h * 1099511628211ull + q.buttons + uint64_t(q.left_x * 100 + 200) * 65537 + uint64_t(q.kind);
    return h;
}
void playback() {
    Session s;
    auto live = game(1, 300);
    live.end = play(live.settings, live.pads);
    s.replays.finished(live);
    s.restart();
    CHECK(s.press(1, PAD_A) == Event::Confirm);
    const auto& r = *s.replays.pick();
    Playback p;
    CHECK(p.done() && !p.next() && !p.same_end(0));
    // Any other settings or build is refused before the first frame.
    CHECK(!p.start(r, "build 1", r.settings + "x") && !p.start(r, "build 1", "") && !p.start(r, "build 2", r.settings) && !p.start({}, "", "") && p.done() && !p.next());
    CHECK(p.start(r, "build 1", live.settings) && !p.done());
    std::vector<driver::Pads> fed;
    while (auto pads = p.next()) {
        CHECK(!p.same_end(live.end) || p.done());
        fed.push_back(*pads);
    }
    CHECK(p.done() && fed.size() == 300 && equal(fed[0], live.pads[0]) && equal(fed[299], live.pads[299]));
    CHECK(p.same_end(play(r.settings, fed)) && !p.same_end(play("other", fed)));
    CHECK(p.start(r, "build 1", live.settings) && equal(*p.next(), live.pads[0]));    // again from the start
    CHECK(!p.start(r, "build 2", live.settings) && p.done() && !p.same_end(live.end));
}
void vanilla_bypass() {
    Session s;
    s.replays.finished(game(1));
    s.restart();
    CHECK(s.press(0, PAD_A) == Event::Confirm);
    CHECK(!s.replays.open(s.folder, "", true) && !s.replays.open(s.folder, "build 1", true, Profile(2)) && s.replays.pick());
    CHECK(s.replays.open(s.folder, "build 1", true, Profile::Vanilla));
    const int calls = s.folder.calls;
    s.replays.refresh();
    s.replays.autosave(true);
    CHECK(s.replays.finished(game(2)) == Kept::Nothing && s.replays.save_previous() == Kept::Nothing && s.replays.list().empty() && !s.replays.pick());
    for (uint32_t b = 1; b <= PAD_STICK_R; b <<= 1) for (int port : {0, 1}) CHECK(s.press(port, b) == Event::None);
    CHECK(s.folder.calls == calls && s.folder.files.size() == 1);
}
} // namespace

int main() {
    return run_cases("replay", {{"autosave and save previous", autosave_and_previous}, {"storage that fails", storage_that_fails},
        {"selection after a restart", selection_after_restart}, {"missing, corrupt and incompatible", missing_corrupt_and_incompatible},
        {"playback against the settings", playback}, {"Vanilla bypass", vanilla_bypass}});
}
