// SPDX-License-Identifier: GPL-3.0-or-later
// Fresh menu presses from the same pads the driver is given. Use one reader for all menus,
// and a new one when they come back after a match.
#pragma once
#include "../../runtime/driver/driver.h"
#include <array>
#include <cmath>
#include <cstdint>

namespace presentation {
constexpr int PORTS = driver::PLAYERS;
enum MenuButton : uint32_t {
    MENU_LEFT = 1, MENU_RIGHT = 2, MENU_NEXT = 4, MENU_PREVIOUS = 8,
    MENU_JUMP = 16, MENU_JUMP_BACK = 32, MENU_CONFIRM = 64, MENU_CANCEL = 128, MENU_RANDOM = 256,
    MENU_UP = 512, MENU_DOWN = 1024, MENU_FAST = 2048
};
struct MenuInput {
    std::array<bool, PORTS> plugged{};
    std::array<uint32_t, PORTS> pressed{};    // MenuButton bits that went down in this frame, without MENU_FAST
    std::array<uint32_t, PORTS> held{};       // and all that are down
    std::array<bool, PORTS> initial{};        // first sample or change of controller kind
};

class MenuPads {
    struct Held { os::PadKind kind = os::PadKind::None; uint32_t buttons = 0; };
    std::array<Held, PORTS> held{};

    static uint32_t down(const os::Pad& pad, uint32_t before) {
        struct Pair { uint32_t pad, menu; };
        static constexpr Pair map[] = {
            {os::PAD_LEFT, MENU_LEFT}, {os::PAD_RIGHT, MENU_RIGHT}, {os::PAD_X, MENU_NEXT}, {os::PAD_Y, MENU_PREVIOUS},
            {os::PAD_R, MENU_JUMP}, {os::PAD_L, MENU_JUMP_BACK}, {os::PAD_A, MENU_CONFIRM}, {os::PAD_B, MENU_CANCEL},
            {os::PAD_PLUS, MENU_RANDOM}, {os::PAD_UP, MENU_UP}, {os::PAD_DOWN, MENU_DOWN}, {os::PAD_ZR, MENU_FAST}};
        uint32_t now = 0;
        for (const auto& m : map) if (pad.buttons & m.pad) now |= m.menu;
        // The stick has to come most of the way back before the same side counts again.
        const auto pushed = [&](float v, uint32_t side) { return v >= (before & side ? .3f : .6f) && v <= 1.f; };
        // A diagonal counts as the side it leans to.
        const bool upright = std::abs(pad.left_y) > std::abs(pad.left_x);
        if (!upright && pushed(-pad.left_x, MENU_LEFT)) now |= MENU_LEFT;
        if (!upright && pushed(pad.left_x, MENU_RIGHT)) now |= MENU_RIGHT;
        if (upright && pushed(pad.left_y, MENU_UP)) now |= MENU_UP;
        if (upright && pushed(-pad.left_y, MENU_DOWN)) now |= MENU_DOWN;
        return now;
    }
public:
    // One call per menu frame, whichever screen is open.
    MenuInput read(const driver::Pads& pads) {
        MenuInput out;
        for (int i = 0; i < PORTS; ++i) {
            const auto& pad = pads.player[i];
            if (pad.kind == os::PadKind::None || pad.kind > os::PadKind::GameCube) {
                held[i] = {};
                continue;
            }
            // The first sample of a controller is only a starting point. What it already
            // holds then does nothing until it is released and pressed again.
            const bool known = pad.kind == held[i].kind;
            const uint32_t before = known ? held[i].buttons : 0, now = down(pad, before);
            out.plugged[i] = true;
            out.initial[i] = !known;
            out.held[i] = now;
            if (known) out.pressed[i] = now & ~before & ~MENU_FAST;
            held[i] = {pad.kind, now};
        }
        return out;
    }
};
} // namespace presentation
