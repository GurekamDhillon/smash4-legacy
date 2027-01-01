// SPDX-License-Identifier: GPL-3.0-or-later
// Menus on real files: settings and tag outfits over a restart, the outfit list, and both players on the screen.
#include "../../game/presentation/fighter_screen.h"
#include "../../game/presentation/host_files.h"
#include "../../game/presentation/menus.h"
#include "cases.h"
#include <random>
#include <stdexcept>

using namespace presentation;
using namespace os;
namespace {
namespace fs = std::filesystem;
struct Other final : StageCatalog, ReplayStore {
    std::vector<Stage> stages() override {
        const auto one = [](const char* n) { return Field{n, 1}; };
        const Geometry g{{one("floor")}, {one("ledge")}, {one("1x"), one("1y"), one("2x"), one("2y")},
                         {one("box")}, {one("l"), one("r"), one("t"), one("b")}};
        return {{"arena", "picture", g, {}}};
    }
    std::vector<std::string> names() override { return {}; }
    std::optional<std::string> read(const std::string&) override { return {}; }
    bool write(const std::string&, const std::string&) override { return true; }
};
struct Folder {
    fs::path path = fs::temp_directory_path() / ("s4-host-" + std::to_string(std::random_device{}()));
    fs::path profile = path / "legacy", list = path / "outfits.txt";
    Folder() {
        if (!fs::create_directory(path)) throw std::runtime_error("test directory already exists");
        std::string text = "s4-outfits-1\n";
        for (const std::string who : {"Fx\tFox", "Fc\tFalco", "sonic\tSonic"}) for (int i = 0; i < 10; ++i) {
            const auto slot = "c0" + std::to_string(i);
            text += who + "\t" + slot + "\n";
            for (const char* name : {"costume.zip", "portrait.zip", "stock.nut"})
                CHECK(files::write(path / "review/fighters" / who.substr(0, who.find('\t')) / slot / name, "made up"));
        }
        CHECK(files::write(list, text));
    }
    ~Folder() { fs::remove_all(path); }
};
// One start of the program.
struct Run {
    FileCatalog fighters;
    FileOptions options;
    Other other;
    Menus menus;
    driver::Pads held{{{PadKind::GameCube}, {PadKind::Pro}}};
    bool opened;

    explicit Run(const Folder& f, std::array<std::string, PORTS> names = {"a/b", "con"}, Profile profile = Profile::Legacy)
        : fighters(f.list, f.profile), options(f.profile) {
        SessionSetup s;
        s.build = "build 1";
        s.friendlies.rotation = Rotation::Same;
        s.names = names;
        s.profile = profile;
        opened = menus.open({fighters, other, options, other}, s);
        menus.frame(held);
    }
    void tap(uint32_t one, uint32_t two) {
        held.player[0].buttons = one; held.player[1].buttons = two;
        menus.frame(held);
        held.player[0].buttons = held.player[1].buttons = 0;
        menus.frame(held);
    }
    void to_fighters() { tap(PAD_A, 0); tap(PAD_A, 0); CHECK(menus.place() == Place::Fighters); }
    std::vector<Sprite> screen() {
        return fighter_screen(menus.fighters(), fighters.fighters(), [&](const std::string& id) { return fighters.name(id); });
    }
};
const Sprite* find(const std::vector<Sprite>& all, Sprite::Kind kind, const std::string& id, int port) {
    for (const auto& s : all) if (s.kind == kind && s.id == id && s.port == port) return &s;
    return nullptr;
}

void restart() {
    Folder f;
    {
        Run run(f);
        CHECK(run.opened);
        run.to_fighters();
        run.tap(0, PAD_RIGHT);                          // off player one's fighter, or they would not share outfits
        run.tap(PAD_X, PAD_R);
        run.tap(PAD_X, 0);
        run.tap(PAD_A, PAD_A);
        CHECK(run.menus.game().players[0].preview.id == "c02" && run.menus.game().players[1].preview.id == "c02");
        CHECK(!run.fighters.failed);
        run.tap(PAD_B, 0);
        run.tap(PAD_B, 0);                              // back to the main menu, then options
        run.tap(PAD_DOWN, 0);
        run.tap(PAD_DOWN, 0);
        run.tap(PAD_A, 0);
        CHECK(run.menus.place() == Place::Options);
        run.tap(PAD_R, PAD_R);
        run.tap(PAD_RIGHT, PAD_DOWN);
        run.tap(0, PAD_RIGHT);
        run.tap(PAD_B, 0);
    }
    CHECK(fs::exists(f.profile / "options" / files::safe("a/b")) && fs::exists(f.profile / "tags" / files::safe("con")));
    for (const auto& file : fs::recursive_directory_iterator(f.profile)) CHECK(file.path().extension() != ".new");
    Run again(f);
    CHECK(again.menus.options().value(0, "manual_landing") == 1 && again.menus.options().value(1, "manual_landing") == 0);
    CHECK(again.menus.options().value(0, "buffer") == 0 && again.menus.options().value(1, "buffer") == 1);
    CHECK(again.menus.fighters().view(0).focus == "Fx" && again.menus.fighters().view(0).preview.id == "c02");
    again.to_fighters();
    again.tap(0, PAD_RIGHT);
    CHECK(again.menus.fighters().view(1).focus == "Fc" && again.menus.fighters().view(1).preview.id == "c02");
    // Settings follow the tag to the other port, and a guest has none.
    Run swapped(f, {"con", ""});
    CHECK(swapped.menus.options().value(0, "buffer") == 1 && swapped.menus.options().value(1, "manual_landing") == 0);
    CHECK(swapped.menus.fighters().view(1).preview.id != "c02");
}

void single_tag_claim() {
    for (int owner : {0, 1}) {
        Folder f;
        std::array<std::string, PORTS> names{};
        names[owner] = "Solo";
        const auto enter = [](Run& run) {
            for (uint32_t key : {PAD_A, PAD_DOWN, PAD_DOWN, PAD_A}) run.tap(key, 0);
            CHECK(run.menus.place() == Place::Options);
        };
        {
            Run save(f, names);
            enter(save);
            for (uint32_t key : {PAD_RIGHT, PAD_R, PAD_RIGHT, PAD_DOWN, PAD_RIGHT, PAD_B})
                save.tap(owner ? 0 : key, owner ? key : 0);
            CHECK(save.menus.place() == Place::Main && !save.menus.options().save_failed());
        }
        Run run(f, names);
        enter(run);
        const auto verify = [&](int holder) {
            for (int seat : {0, 1}) {
                const bool named = seat == holder;
                CHECK(run.menus.fighters().tags()[seat] == (named ? "Solo" : ""));
                for (const char* id : {"a", "manual_landing", "buffer"})
                    CHECK(run.menus.options().value(seat, id) == int(named));
                auto pad = run.held.player[seat];
                pad.buttons = PAD_A;
                CHECK(run.menus.options().remap(seat, pad).buttons == (named ? PAD_B : PAD_A));
            }
        };
        const auto change = [&](int seat) { run.tap(seat ? 0 : PAD_PLUS, seat ? PAD_PLUS : 0); };
        verify(owner);
        change(owner);
        verify(-1);
        run.tap(PAD_PLUS, PAD_PLUS);
        verify(-1);
        for (int seat : {1 - owner, owner}) {
            change(seat);
            verify(seat);
            change(seat);
            verify(-1);
        }
    }
}

void mirror_tag_swap() {
    Folder f;
    {
        Run first(f);
        first.to_fighters();
        CHECK(first.menus.fighters().choose(0, "Fx", "c02"));
        CHECK(first.menus.fighters().choose(1, "Fx", "c04"));
        first.tap(PAD_A, PAD_A);
        CHECK(!first.fighters.failed);
        first.tap(PAD_B, PAD_B);
        first.tap(PAD_B, PAD_B);
        first.tap(PAD_DOWN, 0);
        first.tap(PAD_DOWN, 0);
        first.tap(PAD_A, 0);
        first.tap(PAD_R, 0);
        first.tap(PAD_RIGHT, 0);
        first.tap(PAD_B, 0);
    }
    for (int guest : {0, 1}) {
        Run run(f);
        for (uint32_t key : {PAD_A, PAD_DOWN, PAD_DOWN, PAD_A}) run.tap(key, 0);
        CHECK(run.menus.place() == Place::Options);
        // Each saved outfit initially occupies the slot the other tag needs.
        const auto swap = [&](int port) { run.tap(port ? 0 : PAD_PLUS, port ? PAD_PLUS : 0); };
        swap(guest);
        swap(1-guest);
        swap(guest);
        for (uint32_t key : {PAD_B, PAD_UP, PAD_UP, PAD_A}) run.tap(key, 0);
        CHECK(run.menus.place() == Place::Fighters);
        run.tap(PAD_A, PAD_A);
        run.tap(PAD_PLUS, 0);
        run.tap(PAD_A, 0);
        const auto verify = [&] {
            CHECK(run.menus.playing() == Go::Game);
            const auto p = run.menus.game().players;
            CHECK(p[0].tag == "con" && p[0].preview.id == "c04");
            CHECK(p[1].tag == "a/b" && p[1].preview.id == "c02");
            mu_net::SessionDescriptor d;
            CHECK(run.menus.options().apply(d) && d.manual_l_cancel == 2);
        };
        verify();
        run.held.player[1] = {};
        CHECK(run.menus.ended(Outcome::Tie, run.held) == Go::Moved);
        run.tap(PAD_A, 0);
        CHECK(run.menus.place() == Place::Results);
        run.held.player[1] = {PadKind::Pro};
        run.tap(0, PAD_A);
        CHECK(run.menus.place() == Place::Results);
        run.tap(0, PAD_A);
        verify();
        CHECK(run.fighters.saved("con", "Fx") == "c04" && run.fighters.saved("a/b", "Fx") == "c02");
    }
}

void vanilla() {
    Folder f;
    Run run(f, {"a/b", "con"}, Profile::Vanilla);
    CHECK(run.opened && run.menus.place() == Place::Closed && run.screen().empty());
    run.tap(PAD_A, PAD_X);
    CHECK(!fs::exists(f.profile));                      // nothing was made
}

void damaged_and_missing() {
    Folder f;
    const auto good = files::read(f.list);
    for (const std::string text : {"", "s4-outfits-2\nFx\tFox\tc00\n", "s4-outfits-1\nFx\tFox\n", "s4-outfits-1\nFx\t\tc00\n", "s4-outfits-1\n\n",
                                   "s4-outfits-1\nFx\tFox\tc00\tmore\n"}) {
        CHECK(files::write(f.list, text));
        CHECK(!Run(f).opened);
    }
    CHECK(files::write(f.list, good));
    fs::remove(f.path / "review/fighters/Fx/c01/stock.nut");
    Run run(f);
    CHECK(run.opened);
    run.to_fighters();
    run.tap(0, PAD_RIGHT);
    run.tap(PAD_X, 0);
    CHECK(run.menus.fighters().view(0).preview.id == "c02");    // the one without a stock is passed over
    FileCatalog catalog(f.list, f.profile);
    for (const std::string row : {"../Fx\tFox\tc00", "Fx\tFox\t..", "C:\\Fx\tFox\tc00", "Fx\tFox\t/slot"}) {
        CHECK(files::write(f.list, "s4-outfits-1\nFx\tFox\tc00\n" + row + "\n"));
        CHECK(catalog.fighters().empty() && catalog.name("Fx") == "Fx");
    }
    catalog.save("t", "Fx", "c03");
    catalog.save("t", "Fc", "c04");
    catalog.save("t", "Fx", "c00\nFc\tc08");
    CHECK(catalog.failed);
    CHECK(catalog.saved("t", "Fx") == "c03" && catalog.saved("t", "Fc") == "c04" && catalog.saved("T", "Fx").empty());
    CHECK(files::write(f.profile / "tags" / files::safe("t"), "s4-tag-1\nFx\tc03\nFc"));
    CHECK(catalog.saved("t", "Fx").empty());
    CHECK(files::write(f.profile / "tags" / files::safe("t"), "s4-tag-2\nFx\tc03\n") && catalog.saved("t", "Fx").empty());
    std::string long_one = "s4-tag-1\nFx\tc03\n";
    while (long_one.size() <= files::LIMIT) long_one += "Fc\tc04\n";
    CHECK(files::write(f.profile / "tags" / files::safe("t"), long_one) && catalog.saved("t", "Fx").empty());
}

void names_to_show() {
    Folder f;
    const auto path = f.path / "stages.txt";
    CHECK(read_names(path).empty());
    CHECK(files::write(path, "s4-names-1\narena\tThe Arena\nharbor\tL'\xC3\xAEle\n"));
    CHECK((read_names(path) == std::map<std::string, std::string>{{"arena", "The Arena"}, {"harbor", "L'\xC3\xAEle"}}));
    for (const char* text : {"s4-names-2\narena\tA\n", "s4-names-1\narena\n", "s4-names-1\narena\t\n", "s4-names-1\n\tA\n", "s4-names-1\na\tA\tB\n",
                             "s4-names-1\na\tA\na\tB\n"})
        CHECK(files::write(path, text) && read_names(path).empty());
}

void storage_that_fails() {
    Folder f;
    CHECK(files::write(f.profile, "a file where the folder should be"));
    Run run(f);
    run.to_fighters();
    run.tap(0, PAD_RIGHT);
    run.tap(PAD_X, 0);
    run.tap(PAD_A, 0);
    CHECK(run.fighters.failed && run.menus.fighters().view(0).confirmed && run.menus.fighters().view(0).preview.id == "c01");
    CHECK(!run.options.save("a", "text") && run.options.load("a").empty());
    // The old text stays if the new one cannot take its place.
    CHECK(files::write(f.path / "kept.txt", "old") && fs::create_directory(f.path / "kept.txt.new"));
    CHECK(!files::write(f.path / "kept.txt", "new") && files::read(f.path / "kept.txt") == "old");
    CHECK(fs::is_directory(f.path / "kept.txt.new"));
    CHECK(files::write(f.path / "other", "old") && files::write(f.path / "other.new", "not ours"));
    CHECK(!files::write(f.path / "other", "new") && files::read(f.path / "other") == "old");
    CHECK(files::read(f.path / "other.new") == "not ours");
    CHECK(!files::write(f.path / "review", "a file where a full folder is") && !fs::exists(f.path / "review.new"));
    std::error_code error;                              // a full disk, where the system has one to try
    if (fs::exists("/dev/full", error)) {
        fs::remove(f.path / "kept.txt.new");
        fs::create_symlink("/dev/full", f.path / "kept.txt.new");
        CHECK(!files::write(f.path / "kept.txt", "new") && files::read(f.path / "kept.txt") == "old");
    }
}

void discard_page() {
    Folder f;
    {
        Run run(f);
        for (uint32_t key : {PAD_A, PAD_DOWN, PAD_DOWN, PAD_A}) run.tap(key, 0);
        run.tap(PAD_R, PAD_R);
        run.tap(PAD_RIGHT, PAD_DOWN);
        run.tap(0, PAD_RIGHT);
        run.tap(PAD_B, 0);
        const auto saved = run.options.load("a/b");
        CHECK(!saved.empty());
        // Fail only the first player's save. The second player's baseline must advance.
        CHECK(fs::create_directories(run.options.folder / (files::safe("a/b") + ".new")));
        run.tap(PAD_A, 0);
        run.tap(PAD_LEFT, PAD_RIGHT);
        run.tap(PAD_B, 0);
        CHECK(run.menus.options().save_failed() && run.options.load("a/b") == saved);
        run.tap(PAD_A, 0);
        run.tap(0, PAD_RIGHT);
        run.tap(PAD_ZR | PAD_A, PAD_ZR | PAD_A);
        CHECK(!run.menus.options().save_failed());
        run.tap(0, PAD_B);
        CHECK(!run.menus.options().save_failed() && run.options.load("a/b") == saved);
    }
    Run reload(f);
    CHECK(reload.menus.options().value(0, "manual_landing") == 1);
    CHECK(reload.menus.options().value(1, "buffer") == 2);
}

void save_again() {
    // Two tags wait for the disk. Until then they hold for the session, and afterwards nothing older is lost.
    Folder f;
    FileCatalog catalog(f.list, f.profile);
    catalog.save("one", "Fx", "c01");
    fs::rename(f.profile, f.path / "away");
    CHECK(files::write(f.profile, "in the way"));
    catalog.save("one", "Fc", "c02");
    catalog.save("two", "Fx", "c03");
    CHECK(catalog.failed && !catalog.retry() && catalog.failed);
    CHECK(catalog.saved("one", "Fc") == "c02" && catalog.saved("two", "Fx") == "c03" && catalog.saved("two", "Fc").empty());
    fs::remove(f.profile);
    fs::rename(f.path / "away", f.profile);
    CHECK(catalog.saved("one", "Fx") == "c01");             // on the disk, while another fighter of the tag waits
    CHECK(catalog.retry() && !catalog.failed);
    FileCatalog fresh(f.list, f.profile);
    CHECK(fresh.saved("one", "Fx") == "c01" && fresh.saved("one", "Fc") == "c02" && fresh.saved("two", "Fx") == "c03");
    // It is not kept longer than that: what another start saves is seen.
    fresh.save("two", "Fx", "c00");
    CHECK(catalog.saved("two", "Fx") == "c00" && catalog.retry() && fresh.saved("two", "Fx") == "c00");
    // One tag that cannot be saved does not hold up the other.
    CHECK(fs::create_directories(f.profile / "tags" / (files::safe("one") + ".new")));
    catalog.save("one", "Fx", "c04");
    catalog.save("two", "Fx", "c05");
    CHECK(catalog.failed && fresh.saved("one", "Fx") == "c01" && fresh.saved("two", "Fx") == "c05" && catalog.saved("one", "Fx") == "c04");
}

void both_players_on_screen() {
    Folder f;
    Run run(f, {"", "TAG"});
    run.to_fighters();
    const auto portrait = [&](const char* who, const char* slot) {
        // The catalog resolves the list parent. Windows TEMP may use an
        // 8.3 alias, so compare the complete path under its canonical root.
        return (fs::canonical(f.path) / "review/fighters" / who / slot / "portrait.zip").generic_string();
    };
    run.tap(0, PAD_RIGHT);
    run.tap(PAD_X, 0);
    auto s = run.screen();
    const auto* one = find(s, Sprite::Portrait, portrait("Fx", "c01"), 0);
    const auto* two = find(s, Sprite::Portrait, portrait("Fc", "c00"), 1);
    CHECK(one && two && one->x + one->w < two->x && one->y == two->y);
    CHECK(find(s, Sprite::Text, "Fox", 0) && find(s, Sprite::Text, "Falco", 1));
    CHECK(find(s, Sprite::Text, "2 / 10", 0) && find(s, Sprite::Text, "1 / 10", 1));
    CHECK(find(s, Sprite::Text, "PLAYER 1", 0) && find(s, Sprite::Text, "TAG", 1) && !find(s, Sprite::Text, "READY", 1));
    const auto* cursor = find(s, Sprite::Layer, "cell-selected-p2", 1);
    CHECK(cursor && cursor->x == fighter_cell(1, 3).x - 7);
    // Both on one fighter: two portraits, two tokens that do not cover each other.
    run.tap(0, PAD_LEFT);
    run.tap(0, PAD_A);
    s = run.screen();
    const auto *a = find(s, Sprite::Layer, "token-p1", 0), *b = find(s, Sprite::Layer, "token-p2", 1);
    CHECK(a && b && a->x + a->w <= b->x && find(s, Sprite::Text, "READY", 1));
    CHECK(find(s, Sprite::Portrait, portrait("Fx", "c01"), 0) && find(s, Sprite::Portrait, portrait("Fx", "c00"), 1));
    // Without a second controller its panel says so, and nothing of it stays behind.
    run.held.player[1].kind = PadKind::None;
    run.menus.frame(run.held);
    s = run.screen();
    CHECK(find(s, Sprite::Layer, "slot-none-p2", 1) && !find(s, Sprite::Layer, "cell-selected-p2", 1));
    for (const auto& x : s) CHECK(x.port != 1 || x.id == "slot-none-p2");
    for (const auto& x : s) CHECK(x.id.find("cpu") == std::string::npos);
    fs::remove(f.path / "review/fighters/Fx/c01/stock.nut");
    CHECK(run.screen().empty());
    CHECK(files::write(f.list, "s4-outfits-1\nFc\tFalco\tc00\n"));
    CHECK(run.screen().empty());
    fs::remove(f.list);
    CHECK(run.screen().empty());
}

void grid() {
    for (int count : {1, 12, 13, 48, 56, 58, 60}) for (int i = 0; i < count; ++i) {
        const auto c = fighter_cell(i, count);
        CHECK(c.x >= 180 && c.x + c.w <= 1276 && c.y >= 140 && c.y + c.h <= 504);
        for (int j = 0; j < i; ++j) {
            const auto o = fighter_cell(j, count);
            CHECK(c.y != o.y ? c.y - o.y >= c.h : c.x - o.x >= 86);
        }
    }
    CHECK(fighter_cell(0, 57).x == 194 && fighter_cell(56, 57).x == 194 + 1.5f * 86 + 8 * 86);   // as the design has it
}
} // namespace

// run.py starts a fresh process for each step. The fixture recreates
// its catalog, while only the dedicated profile survives the restart.
int restart_step(const std::string& step, const fs::path& profile) {
    Folder f;
    f.profile = profile;
    Run run(f);
    CHECK(run.opened);
    const auto& settings = run.menus.options();
    CHECK(settings.value(0, "manual_landing") == (step == "save" ? 0 : 1));
    CHECK(settings.value(1, "buffer") == (step == "save" ? 0 : 1));
    CHECK(settings.value(0, "buffer") == 0 && settings.value(1, "manual_landing") == 0);
    if (step != "verify") {
        run.tap(PAD_A, 0);
        run.tap(PAD_DOWN, 0);
        run.tap(PAD_DOWN, 0);
        run.tap(PAD_A, 0);
        CHECK(run.menus.place() == Place::Options);
        run.tap(PAD_R, PAD_R);
        run.tap(step == "save" ? PAD_RIGHT : PAD_LEFT, PAD_DOWN);
        run.tap(0, PAD_RIGHT);
        CHECK(settings.value(0, "manual_landing") == (step == "save" ? 1 : 0));
        CHECK(settings.value(1, "buffer") == (step == "save" ? 1 : 2));
        if (step == "save") {
            run.tap(PAD_B, 0);
            CHECK(run.menus.place() == Place::Main);
        }
        // In the discard process, exit while editing without pressing Back.
    }
    std::printf("profile %s, %u checks, %u failures\n", step.c_str(), checks, failures);
    return failures ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc == 3) {
        const std::string step = argv[1];
        if (step == "save" || step == "discard" || step == "verify") return restart_step(step, argv[2]);
    }
    if (argc != 1) return 2;
    return run_cases("host", {{"settings and tags after a restart", restart}, {"Vanilla makes nothing", vanilla},
        {"one saved tag claimed by either pad", single_tag_claim},
        {"mirror tag swap through restart, reconnect and rematch", mirror_tag_swap},
        {"damaged and missing files", damaged_and_missing}, {"names to show", names_to_show}, {"storage that fails", storage_that_fails},
        {"save again", save_again}, {"discard after partial save", discard_page},
        {"both players on the screen", both_players_on_screen}, {"grid", grid}});
}
