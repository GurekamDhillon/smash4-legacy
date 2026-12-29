// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/modes/stage_restore.h"
#include "../../game/modes/replay.h"
#include <cassert>
#include <iomanip>
#include <iostream>
#ifdef NDEBUG
#error These fixtures require assertions
#endif

using namespace presentation;
using namespace modes;
struct Catalog final : StageCatalog {
    int reads = 0;
    std::vector<Stage> list;
    std::vector<Stage> stages() override { ++reads; return list; }
    explicit Catalog(bool reverse) {
        Geometry g;
        for (auto part : geometry_parts) (g.*part.second).resize(4 * PORTS, {"x", 42});
        auto bad = g;
        bad.camera.front().bits++;
        for (std::string id : {"north", "south"}) {
            list.push_back({id, id + "-legal", g, {
                {"snow", id + "-snow", g}, {"rain", id + "-rain", g},
                {"secret", "secret", g, Offer::Hidden}, {"old", "old", g, Offer::Disabled},
                {"broken", "broken", bad}}});
            auto& looks = list.back().alternates;
            if (reverse) std::reverse(looks.begin(), looks.end());
        }
        if (reverse) std::reverse(list.begin(), list.end());
    }
};

// The wire format here is only for synthetic inter-process testing.
void save(const StageCheckpoint& c) {
    const auto& s = c.session;
    std::cout << c.version << ' ' << int(s.profile) << ' ' << s.build << ' ' << s.rules << ' '
              << int(s.alternates) << ' ' << s.seed << ' ' << std::quoted(c.catalog) << ' ' << c.draws << ' '
              << c.history.size() << '\n';
    for (const auto& d : c.history)
        std::cout << std::quoted(d.stage) << ' ' << std::quoted(d.variant) << ' ' << d.result.stage
                  << ' ' << d.result.variant << ' ' << d.result.preview << '\n';
}

StageCheckpoint load() {
    StageCheckpoint c;
    auto& s = c.session;
    int profile, mode;
    size_t count;
    assert(std::cin >> c.version >> profile >> s.build >> s.rules >> mode >> s.seed >> std::quoted(c.catalog)
                    >> c.draws >> count);
    assert(profile == 0 && count == 19 && c.draws == 32);
    s.profile = Profile(profile);
    s.alternates = Alternates(mode);
    c.history.resize(count);
    for (auto& d : c.history)
        assert(std::cin >> std::quoted(d.stage) >> std::quoted(d.variant)
                        >> d.result.stage >> d.result.variant >> d.result.preview);
    return c;
}

void replay_test(const std::string& action, const fs::path& dir) {
    const bool write = action == "write";
    Catalog source(!write);
    StageSession s{Profile::Legacy, "fixture1", "stock", Alternates::Random, 71};
    StageRun stage;
    assert(stage.open(source,s) && stage.confirm("") && stage.confirm("north"));
    const std::string match("roster\0save",11);
    ReplayDirectory store(dir);
    Replays menu;
    assert(menu.open(store,s.build,true,Profile::Vanilla));
    assert(menu.finished({}) == Kept::Nothing && menu.save_previous()==Kept::Nothing);
    assert(menu.open(store,s.build,true));
    auto update = [](uint64_t hash, const driver::Pads& pads) {
        for (const auto& pad : pads.player) {
            host::pad_wire::Bytes wire{};
            assert(host::pad_wire::pack(pad,wire));
            for (auto b : wire) hash = hash * 131 + b;
        }
        return hash;
    };
    if (write) {
        assert(!fs::exists(dir));
        ConfirmedReplay capture(stage,match), gap(stage,match);
        assert(!gap.confirm(2,{},0) && !gap.finish(1));
        assert(replay_settings(stage,std::string(replay_file::most_text+1,'x')).empty());
        for (int seat : {0,1}) {
            for (float axis : {.123f, 1.5f}) {
                ConfirmedReplay invalid(stage,match);
                driver::Pads pads{};
                pads.player[seat] = {os::PadKind::Pro, os::PAD_A, axis};
                assert(invalid.confirm(1,{},0));
                assert(!invalid.confirm(2,pads,0) && !invalid.confirm(2,{},0));
                assert(!invalid.finish(1));
            }
        }
        uint64_t hash = 0;
        for (int n = 1; n <= 300; ++n) {
            driver::Pads pads{};
            pads.player[0].kind = os::PadKind::GameCube;
            pads.player[0].buttons = n % 3 ? os::PAD_A : os::PAD_B;
            if (n != 17) pads.player[1] = {os::PadKind::Pro, os::PAD_X, n%2 ? .25f : -.5f};
            hash = update(hash,pads);
            assert(capture.confirm(n,pads,hash));
        }
        auto game = capture.finish(300);
        assert(game && !capture.finish(300));
        // Block the directory, then restore storage and retry the exact recording.
        std::ofstream(dir) << "unavailable";
        assert(menu.finished(*game)==Kept::Failed);
        assert(fs::remove(dir));
        // Occupied temporary slots must not consume the pending recording.
        assert(fs::create_directory(dir));
        std::ofstream(dir/".writing-0") << "other file";
        for (int i=1; i<64; ++i) assert(fs::create_directory(dir/(".writing-"+std::to_string(i))));
        assert(menu.save_previous()==Kept::Failed && store.names().empty());
        assert(fs::remove(dir/".writing-63"));
        assert(menu.save_previous()==Kept::Saved && menu.save_previous()==Kept::Saved);
        assert(fs::file_size(dir/".writing-0")==10 && !fs::exists(dir/".writing-63"));
        assert(store.read("replay-000001")==replay_file::write(*game));
        assert(store.names().size()==1 && !store.write("replay-000001","collision"));
        assert(!store.write("../escape","ignored") && !store.read("../escape"));
        menu.autosave(false);
        assert(menu.finished(*game)==Kept::Memory && menu.save_previous()==Kept::Saved);
        menu.autosave(true);
        assert(menu.finished(*game)==Kept::Saved && store.names().size()==3);
        return;
    }
    menu.refresh();
    assert(menu.list().size()==3 && menu.list().front().id=="replay-000003");
    MenuInput press{};
    press.plugged[1]=true;
    press.pressed[1]=MENU_CONFIRM;
    assert(menu.tick(press)==Event::Confirm && menu.pick());
    const auto& game=*menu.pick();
    Playback player;
    const auto settings=replay_settings(stage,match);
    assert(!player.start(game,"wrong",settings) && !player.start(game,s.build,replay_settings(stage,"changed")));
    // Keep the seed, successful picks and IDs identical, but change the
    // catalog underneath them. Old settings lacking that identity fail closed.
    Catalog modified(false);
    modified.list.front().alternates.back().geometry.camera.front().bits++;
    StageRun altered;
    assert(altered.open(modified,s) && altered.confirm("") && altered.confirm("north"));
    assert(altered.selection().pick()==stage.selection().pick());
    const auto other=replay_settings(altered,match);
    assert(!other.empty() && !player.start(game,s.build,other) && player.done());
    auto old=game;
    old.settings.at(std::string("s4-stage-replay-").size())='1';
    assert(!player.start(old,s.build,settings));
    assert(stage.confirm("") && !player.start(game,s.build,replay_settings(stage,match)));
    assert(player.start(game,s.build,settings));
    uint64_t hash=0;
    int n=0;
    while (auto pads=player.next()) {
        ++n;
        assert((pads->player[1].kind==os::PadKind::None)==(n==17));
        hash=update(hash,*pads);
    }
    assert(n==300 && player.same_end(hash) && !player.same_end(hash+1) && store.names().size()==3);
    fs::resize_file(dir/"replay-000003",5);
    assert(menu.tick(press)==Event::Preview && menu.list().front().state==Playable::Corrupt);
    assert(fs::remove(dir/"replay-000003"));
    assert(menu.tick(press)==Event::Preview && menu.list().front().state==Playable::Missing);
    assert(store.read("replay-000001")==replay_file::write(game));
}

int main(int argc, char** argv) {
    assert(argc == 3);
    const std::string action = argv[1];
    if (action == "write" || action == "read") {
        replay_test(action,argv[2]);
        return 0;
    }
    const bool reverse = action == "reverse" || action == "resume";
    Catalog source(reverse);
    StageSession s{Profile::Legacy, "fixture1", "stock", Alternates::Random, uint32_t(std::stoul(argv[2]))};
    StageRun run;
    auto vanilla = s;
    vanilla.profile = Profile::Vanilla;
    assert(!run.open(source, vanilla) && source.reads == 0);
    auto manual = s;
    manual.alternates = Alternates::On;
    assert(run.open(source, manual));
    assert(run.selection().view().stage == (reverse ? "south" : "north"));
    assert(run.confirm("north", "secret"));
    for (auto id : {"old", "broken", "missing"}) assert(!run.confirm("north", id));
    assert(run.checkpoint().history.size() == 1 && run.selection().view().variant == "secret");
    assert(run.confirm("north") && run.selection().pick().variant == "legal");
    assert(run.open(source, manual, &run.checkpoint()));
    // Replacing a random choice with its exact displayed ID preserves the
    // preview but skips an RNG draw. Check both directions before the next pick.
    StageRun probe, reference;
    Catalog separate(reverse);
    assert(probe.open(separate, manual) && reference.open(separate, manual));
    assert(probe.confirm("") && reference.confirm(""));
    auto changed = probe.checkpoint();
    const auto first = changed.history.front().result;
    changed.history.front().stage = first.stage;
    changed.history.front().variant = first.variant;
    if (probe.open(separate, manual, &changed)) {
        std::cerr << "accepted a random draw replaced by its explicit result\n";
        return 2;
    }
    assert(probe.selection().view() == StagePick{} && probe.selection().pick() == first);
    for (int i = 0; i < 32; ++i) {
        assert(probe.confirm("") && reference.confirm(""));
        assert(probe.selection().pick() == reference.selection().pick());
    }
    assert(probe.open(separate, manual) && probe.confirm(first.stage));
    changed = probe.checkpoint();
    changed.history.front().stage.clear();
    changed.history.front().variant.clear();
    assert(!probe.open(separate, manual, &changed));
    assert(probe.selection().view() == first && probe.selection().pick() == first);
    assert(run.open(source, s));
    assert(run.confirm("") && run.selection().view() == StagePick{});
    auto saved = run.checkpoint();
    assert(saved.draws == 2);
    assert(!run.open(source, vanilla, &saved) && source.reads == 3);
    auto wrong = saved;
    wrong.session.rules += "2";
    assert(!run.open(source, s, &wrong));
    wrong = saved;
    wrong.version = 1;  // old checkpoints lack draw counts
    assert(!run.open(source, s, &wrong));
    wrong = saved;
    --wrong.draws;
    assert(!run.open(source, s, &wrong));
    wrong = saved;
    wrong.history.back().result.preview.clear();
    assert(!run.open(source, s, &wrong));
    for (const auto& [part, fields] : geometry_parts) {
        Catalog changed(false);
        auto& g = changed.list.front().geometry;
        (g.*fields).front().bits++;
        assert(difference(g, changed.list.front().alternates.front().geometry) == std::string(part) + " x");
        assert(!run.open(changed, s, &saved));
    }
    Catalog empty(false);
    empty.list.clear();
    assert(!run.open(empty, s));
    empty.list = {source.list.front(), source.list.front()};
    assert(!run.open(empty, s));
    assert(run.selection().pick() == saved.history.back().result && run.checkpoint().history.size() == 1);
    if (action == "resume") {
        auto checkpoint = load();
        assert(run.open(source, s, &checkpoint));
    }
    for (size_t i = run.checkpoint().history.size(); i < 64; ++i) {
        if (i == 19 && action == "save") { save(run.checkpoint()); return 0; }
        assert(run.confirm(i % 3 ? "" : "north"));
        const auto& p = run.selection().pick();
        assert(p.variant == "legal" || p.variant == "snow" || p.variant == "rain");
    }
    for (const auto& d : run.checkpoint().history)
        std::cout << d.result.stage << ' ' << d.result.variant << ' ' << d.result.preview << '\n';
}
