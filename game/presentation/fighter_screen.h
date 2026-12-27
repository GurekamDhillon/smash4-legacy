// SPDX-License-Identifier: GPL-3.0-or-later
// What fighter select shows and where, for both players. See docs/presentation/HOST.md.
#pragma once
#include "outfits.h"
#include <functional>

namespace presentation {
// Layers named -p2 other than slot-none-p2 are not drawn yet. A CPU's never stand in for a player's.
// In drawing order, in the 1456 by 819 units of mod/menus/layers/layout.json.
struct Sprite {
    enum Kind { Layer, Portrait, Stock, Text } kind;
    std::string id;                                 // the layer, a catalog file, or the words
    float x = 0, y = 0, w = 0, h = 0;               // text is centered in it
    int port = -1;                                  // whose it is, for its color
};
struct Cell { float x, y, w, h; };

// The grid of the v9 design, with its last row centered. It was drawn for 56 fighters, and 58 fit too.
inline Cell fighter_cell(int index, int count) {
    constexpr int columns = 12;
    const int row = index / columns, last = (count - 1) / columns;
    const int in_row = row == last ? count - last * columns : columns;
    return {194 + (columns - in_row) * 43.f + index % columns * 86.f, 146 + row * 71.f, 122, 69};
}

inline std::vector<Sprite> fighter_screen(const OutfitSelect& select, const std::vector<Fighter>& fighters,
                                          const std::function<std::string(const std::string&)>& name) {
    std::vector<Sprite> out;
    const auto add = [&](Sprite::Kind kind, const std::string& id, float x, float y, float w, float h, int port = -1) {
        out.push_back({kind, id, x, y, w, h, port});
    };
    std::array<View, PORTS> views;
    for (int i = 0; i < PORTS; ++i) views[i] = select.view(i);
    if (views[0].focus.empty()) return out;         // Vanilla, or not open
    add(Sprite::Layer, "background", 0, 0, 1456, 819);
    add(Sprite::Layer, "top-frame-and-back", 0, 0, 1456, 135.9f);
    add(Sprite::Layer, "mode-plate", 356.6f, 52.9f, 246.8f, 72.2f);

    const int count = int(fighters.size());
    for (int i = 0; i < count; ++i) {
        const auto c = fighter_cell(i, count);
        add(Sprite::Layer, "cell-empty", c.x - 5, c.y - 4, 132, 76);
        // Every fighter in the grid wears the first whole outfit, whatever the players try on.
        for (const auto& o : fighters[i].outfits) if (o.complete()) {
            add(Sprite::Stock, o.stock, c.x + 31, c.y + 4, 60, 60);
            break;
        }
    }
    add(Sprite::Layer, "logo-energy-back", 405.5f, 461.3f, 645, 283.2f);
    add(Sprite::Layer, "logo", 479.5f, 511.3f, 491.4f, 197.9f);
    add(Sprite::Layer, "bottom-bar", 0, 762.7f, 1456, 56.3f);
    add(Sprite::Layer, "button-hints", 566.5f, 792.8f, 295.2f, 26.2f);

    // Two on one fighter: the frames lie on each other, so the tokens take a side each.
    for (int i = 0; i < PORTS; ++i) if (views[i].plugged) {
        const int at = find_id(fighters, views[i].focus);
        if (at < 0) continue;
        const auto c = fighter_cell(at, count);
        if (i == 0) add(Sprite::Layer, "cell-selected-p1", c.x - 44.5f, c.y - 36.5f, 211, 141.6f, i);
        else add(Sprite::Layer, "cell-selected-p2", c.x - 7, c.y - 5, 136.5f, 78.5f, i);
        for (const auto& o : fighters[at].outfits) if (o.complete()) {
            add(Sprite::Stock, o.stock, c.x + 24, c.y - 3, 74, 74, i);
            break;
        }
        const float x = i == 0 ? c.x + 2 : c.x + 78, y = c.y + 46;
        add(Sprite::Layer, i == 0 ? "token-p1" : "token-p2", x, y, 41, 42.1f, i);
    }
    for (int i = 0; i < PORTS; ++i) {
        const auto& v = views[i];
        const float x = i == 0 ? 100 : 1116;        // the panel's own corner, 5 and 9.5 inside its layer
        if (!v.plugged) {
            if (i) add(Sprite::Layer, "slot-none-p2", x + 18, 701.8f, 208.7f, 64.3f, i);
            else add(Sprite::Text, "P1 NONE", x + 18, 717, 208, 48, i);
            continue;
        }
        add(Sprite::Layer, i == 0 ? "panel-p1-empty" : "panel-p2-empty", x - 5, 504.5f, 256.5f, 261.6f, i);
        add(Sprite::Portrait, v.preview.portrait, x + 14, 514, 214, 190, i);
        add(Sprite::Stock, v.preview.stock, x + 196, 516, 42, 42, i);
        add(Sprite::Text, name(v.focus), x + 12, 682, 220, 34, i);
        // A refreshed catalog may no longer match the selection made at open.
        const int fighter = find_id(fighters, v.focus);
        if (fighter < 0) return {};
        const auto& outfits = fighters[fighter].outfits;
        const int slot = find_id(outfits, v.preview.id);
        if (slot < 0 || outfits[slot] != v.preview) return {};
        const auto number = std::to_string(slot + 1) + " / " + std::to_string(outfits.size());
        add(Sprite::Text, v.confirmed ? "READY" : (v.tag.empty() ? "PLAYER " + std::to_string(i + 1) : v.tag), x + 30, 722, 184, 38, i);
        add(Sprite::Text, number, x + 150, 548, 88, 22, i);
    }
    return out;
}
} // namespace presentation
