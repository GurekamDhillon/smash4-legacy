// SPDX-License-Identifier: GPL-3.0-or-later
// The smallest host for the outfit screen. A script stands in for the controllers, lines of
// text for the renderer and a map for the saves.
#include "synthetic.h"
#include <cstdio>

using namespace presentation;

int main() {
    synthetic::Catalog catalog;                     // the host's own content and saves go behind this
    catalog.tags[{"AAA", "beta"}] = "c6";

    MenuPads pads;                                  // one for all menus
    OutfitSelect select;
    if (!select.open(catalog, Profile::Legacy)) return 1;    // pass the session's own profile
    select.set_tag(0, "AAA");

    // What both players hold in each menu frame. They pick the same fighter in the same frame.
    constexpr uint32_t script[][PORTS] = {
        {}, {os::PAD_RIGHT, os::PAD_RIGHT}, {}, {0, os::PAD_X}, {}, {os::PAD_A, os::PAD_A}, {}, {0, os::PAD_B}, {}, {0, os::PAD_A}};
    int frame = 0;
    for (const auto& held : script) {
        const driver::Pads sample{{{os::PadKind::GameCube, held[0]}, {os::PadKind::Pro, held[1]}}};
        const auto events = select.tick(pads.read(sample));
        for (int port = 0; port < PORTS; ++port) {
            const auto view = select.view(port);
            const auto& look = view.preview;
            switch (events[port]) {
            case Event::None: break;
            case Event::Preview:                    // draw the portrait and stock in this port's panel
                std::printf("%d  P%d shows %s in %s: %s, %s\n", frame, port + 1, view.focus.c_str(), look.id.c_str(),
                            look.portrait.c_str(), look.stock.c_str());
                break;
            case Event::Confirm:                    // load the costume for the match, keep the stock for the HUD
                std::printf("%d  P%d is ready with %s\n", frame, port + 1, look.costume.c_str());
                break;
            case Event::Cancel: std::printf("%d  P%d is choosing again\n", frame, port + 1); break;
            case Event::Back: std::printf("%d  P%d leaves the screen\n", frame, port + 1); break;
            }
        }
        ++frame;
    }
    return select.view(0).confirmed && select.view(1).confirmed ? 0 : 1;
}
