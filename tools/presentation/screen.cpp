// SPDX-License-Identifier: GPL-3.0-or-later
// Plays a script of presses on the real menus and prints what fighter select shows. Built and drawn by screen.py.
#include "../../game/presentation/fighter_screen.h"
#include "../../game/presentation/host_files.h"
#include "../../game/presentation/menus.h"
#include <cstdio>
#include <cstring>

using namespace presentation;
namespace {
struct Nothing final : StageCatalog, ReplayStore {
    std::vector<Stage> stages() override { return {}; }
    std::vector<std::string> names() override { return {}; }
    std::optional<std::string> read(const std::string&) override { return {}; }
    bool write(const std::string&, const std::string&) override { return true; }
};
} // namespace

// outfits.txt, the profile folder, the two tags, and then one word for each frame: "right,x" is player one's right and
// player two's X in the same frame, and "." is no press.
int main(int count, char** words) {
    if (count < 5) return 2;
    FileCatalog fighters(words[1], words[2]);
    FileOptions options(words[2]);
    Nothing nothing;
    Menus menus;
    SessionSetup setup;
    setup.build = "preview";
    setup.names = {words[3], words[4]};
    if (!menus.open({fighters, nothing, options, nothing}, setup)) return std::fputs("The outfit list cannot be used.\n", stderr), 1;
    const std::pair<const char*, uint32_t> buttons[] = {{".", 0}, {"a", os::PAD_A}, {"b", os::PAD_B}, {"x", os::PAD_X}, {"y", os::PAD_Y},
        {"l", os::PAD_L}, {"r", os::PAD_R}, {"left", os::PAD_LEFT}, {"right", os::PAD_RIGHT}, {"up", os::PAD_UP}, {"down", os::PAD_DOWN}, {"plus", os::PAD_PLUS}};
    const auto tap = [&](uint32_t one, uint32_t two) {
        driver::Pads pads{{{os::PadKind::GameCube, one}, {os::PadKind::Pro, two}}};
        menus.frame(pads);
        pads.player[0].buttons = pads.player[1].buttons = 0;
        menus.frame(pads);
    };
    tap(0, 0);
    tap(os::PAD_A, 0);
    tap(os::PAD_A, 0);                                  // title, main menu, fighter select
    for (int i = 5; i < count; ++i) {
        const auto parts = files::split(words[i], ',');
        uint32_t held[2] = {};
        for (size_t p = 0; p < 2 && p < parts.size(); ++p) {
            const auto at = std::find_if(std::begin(buttons), std::end(buttons), [&](const auto& b) { return parts[p] == b.first; });
            if (at == std::end(buttons)) return std::fprintf(stderr, "Unknown button %s\n", parts[p].c_str()), 2;
            held[p] = at->second;
        }
        tap(held[0], held[1]);
    }
    if (menus.place() != Place::Fighters) return std::fputs("The script left fighter select.\n", stderr), 2;
    const auto screen = fighter_screen(menus.fighters(), fighters.fighters(), [&](const std::string& id) { return fighters.name(id); });
    if (screen.empty()) return std::fputs("The outfit list changed. Reopen fighter select.\n", stderr), 1;
    for (const auto& s : screen)
        std::printf("%d\t%d\t%g\t%g\t%g\t%g\t%s\n", s.kind, s.port, s.x, s.y, s.w, s.h, s.id.c_str());
}
