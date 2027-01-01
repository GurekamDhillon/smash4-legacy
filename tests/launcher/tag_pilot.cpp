// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone launcher fixture. Real option files and jump filter, scripted
// pads and landing clocks. No native title, window or controller access.
#include "../../game/presentation/host_files.h"
#include "../../runtime/driver/landing_jump.h"
#include <cstdio>

namespace {
int save_menu(const char* folder) {
    using namespace presentation;
    FileOptions files(folder);
    OptionsMenu menu;
    MenuPads reader;
    const std::array<std::string, 2> names{"Left/Tag", "Right Tag"};
    if (!menu.open(files, names)) return 1;
    driver::Pads pads{{{os::PadKind::GamePad}, {os::PadKind::Pro}}};
    auto press = [&](uint32_t p1, uint32_t p2) {
        pads.player[0].buttons = p1;
        pads.player[1].buttons = p2;
        menu.tick(reader.read(pads));
        pads.player[0].buttons = pads.player[1].buttons = 0;
        menu.tick(reader.read(pads));
    };
    menu.tick(reader.read(pads));
    press(os::PAD_R, os::PAD_R);
    press(os::PAD_DOWN, os::PAD_DOWN);
    for (int i = 0; i < 9; ++i) press(i < 3 ? uint32_t(os::PAD_RIGHT) : 0u, os::PAD_RIGHT);
    press(os::PAD_B, 0);
    OptionsMenu fresh;
    mu_net::SessionDescriptor descriptor{};
    descriptor.profile = Profile::Legacy;
    if (menu.save_failed() || !fresh.open(files, names) || !fresh.apply(descriptor)) return 2;
    return descriptor.action_buffer[0] == 3 && descriptor.action_buffer[1] == 9 ? 0 : 3;
}
}

int main(int argc, char** argv) {
    using namespace driver::landing;
    if (argc == 3 && std::string_view(argv[1]) == "save-menu") return save_menu(argv[2]);
    if ((argc != 11 && argc != 13) || std::string_view(argv[1]) != "--profile" || std::string_view(argv[2]) != "legacy" ||
        std::string_view(argv[9]) != "--legacy-jump-window") return 4;
    auto buttons = default_buttons;
    if (argc == 13) {
        if (std::string_view(argv[11]) != "--legacy-jump-buttons") return 4;
        auto selected = parse_buttons(argv[12]);
        if (!selected) return 5;
        buttons = *selected;
    }
    const auto windows = parse(argv[10]);
    if (!windows) return 5;
    Actors actors{};
    for (unsigned i = 0; i < actors.size(); ++i) {
        auto& a = actors[i];
        a.handle = i + 1;
        a.kind = i ? 23 : 11;
        a.status = 24;
        a.motion = 109;
        a.rate = i ? 0x3fcf684cu : 0x3fcb2cb3u;
        for (int n = 0; n < (i ? 10 : 8); ++n) {
            a.previous = a.clock;
            a.clock = std::bit_cast<uint32_t>(std::bit_cast<float>(a.clock) + std::bit_cast<float>(a.rate));
        }
        if (early(a) != 5) return 6;
    }
    const driver::Pads x{{{os::PadKind::GamePad, buttons[0]}, {os::PadKind::Pro, buttons[1]}}};
    const auto result = History{}.filter(x, *windows, [&] { return actors; }, buttons);
    if (argc == 13) std::printf("%u,%u ", buttons[0], buttons[1]);
    std::printf("%u,%u -> %d,%d\n", (*windows)[0], (*windows)[1],
                !!result.player[0].buttons, !!result.player[1].buttons);
}
