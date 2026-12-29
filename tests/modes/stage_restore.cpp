// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/modes/stage_restore.h"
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
              << int(s.alternates) << ' ' << s.seed << ' ' << std::quoted(c.catalog) << ' ' << c.history.size() << '\n';
    for (const auto& d : c.history)
        std::cout << std::quoted(d.stage) << ' ' << std::quoted(d.variant) << ' ' << d.result.stage
                  << ' ' << d.result.variant << ' ' << d.result.preview << '\n';
}

StageCheckpoint load() {
    StageCheckpoint c;
    auto& s = c.session;
    int profile, mode;
    size_t count;
    assert(std::cin >> c.version >> profile >> s.build >> s.rules >> mode >> s.seed >> std::quoted(c.catalog) >> count);
    assert(profile == 0 && count == 19);
    s.profile = Profile(profile);
    s.alternates = Alternates(mode);
    c.history.resize(count);
    for (auto& d : c.history)
        assert(std::cin >> std::quoted(d.stage) >> std::quoted(d.variant)
                        >> d.result.stage >> d.result.variant >> d.result.preview);
    return c;
}

int main(int argc, char** argv) {
    assert(argc == 3);
    const std::string action = argv[1];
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
    assert(run.open(source, s));
    assert(run.confirm("") && run.selection().view() == StagePick{});
    auto saved = run.checkpoint();
    assert(!run.open(source, vanilla, &saved) && source.reads == 3);
    auto wrong = saved;
    wrong.session.rules += "2";
    assert(!run.open(source, s, &wrong));
    wrong = saved;
    wrong.version++;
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
