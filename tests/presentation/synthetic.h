// SPDX-License-Identifier: GPL-3.0-or-later
// Two made-up fighters with ten outfits each, and saves in memory. No game IDs, names or files.
#pragma once
#include "../../game/presentation/outfits.h"
#include <map>

namespace synthetic {
using presentation::Team;
constexpr Team colors[] = {Team::None, Team::Red, Team::Blue, Team::Green, Team::Red,
                           Team::Blue, Team::Green, Team::Red, Team::None, Team::None};

struct Catalog final : presentation::Catalog {
    std::vector<presentation::Fighter> list;
    std::map<std::pair<std::string, std::string>, std::string> tags;    // tag and fighter, then the outfit
    int reads = 0, writes = 0;

    Catalog() {
        for (const std::string name : {"alpha", "beta"}) {
            presentation::Fighter fighter{name, {}};
            for (int i = 0; i < 10; ++i) {
                const auto id = "c" + std::to_string(i), file = name + "-" + id;
                fighter.outfits.push_back({id, file + "-costume", file + "-portrait", file + "-stock", colors[i]});
            }
            list.push_back(fighter);
        }
    }
    std::vector<presentation::Fighter> fighters() override { ++reads; return list; }
    std::string saved(const std::string& tag, const std::string& fighter) override {
        ++reads;
        const auto at = tags.find({tag, fighter});
        return at == tags.end() ? "" : at->second;
    }
    void save(const std::string& tag, const std::string& fighter, const std::string& outfit) override {
        ++writes;
        tags[{tag, fighter}] = outfit;
    }
};
} // namespace synthetic
