// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../presentation/stages.h"

namespace modes {
struct StageSession {
    presentation::Profile profile;
    std::string build, rules;
    presentation::Alternates alternates;
    uint32_t seed;
    bool operator==(const StageSession&) const = default;
};

struct StageDecision {
    // Empty stage confirms Random. Explicit looks use stable IDs, including "legal".
    std::string stage, variant;
    presentation::StagePick result;
};

struct StageCheckpoint {
    static constexpr unsigned current_version = 2;
    unsigned version = current_version;
    StageSession session{};
    std::string catalog;
    std::vector<StageDecision> history;
    // Number of random stage and look choices through this checkpoint. A
    // matching preview alone does not prove the RNG advanced the same amount.
    uint64_t draws = 0;
};

// Identity includes even unselected geometry and excluded entries. Canonicalize a
// copy only, since the original order controls browsing. Preserve field order.
inline std::string catalog_identity(std::vector<presentation::Stage> stages) {
    std::string data;
    auto number = [&](auto n) { data += std::to_string(n) + ":"; };
    auto string = [&](const std::string& s) { number(s.size()); data += s; };
    auto item = [&](const auto& entry) {
        string(entry.id);
        string(entry.preview);
        number(static_cast<int>(entry.offer));
        for (const auto& part : presentation::geometry_parts) {
            const auto& fields = entry.geometry.*part.second;
            number(fields.size());
            for (const auto& f : fields) { string(f.name); number(f.bits); }
        }
    };
    auto by_id = [](const auto& a, const auto& b) { return a.id < b.id; };
    std::sort(stages.begin(), stages.end(), by_id);
    number(stages.size());
    for (auto& s : stages) {
        item(s);
        std::sort(s.alternates.begin(), s.alternates.end(), by_id);
        number(s.alternates.size());
        for (const auto& a : s.alternates) item(a);
    }
    return data;
}

class StageRun {
    presentation::StageSelect screen;
    StageCheckpoint log;

public:
    const StageCheckpoint& checkpoint() const { return log; }
    const presentation::StageSelect& selection() const { return screen; }

    // Restore only committed choices. A failed replay leaves the live RNG and
    // cursor untouched. The Legacy adapter never opens a Vanilla catalog.
    bool open(presentation::StageCatalog& source, const StageSession& session,
              const StageCheckpoint* saved = nullptr) {
        if (session.profile != presentation::Profile::Legacy ||
            (saved && (saved->version != StageCheckpoint::current_version || saved->session != session))) return false;
        struct Snapshot final : presentation::StageCatalog {
            std::vector<presentation::Stage> entries;
            std::vector<presentation::Stage> stages() override { return std::move(entries); }
        } snapshot;
        snapshot.entries = source.stages();
        StageRun next;
        next.log.session = session;
        next.log.catalog = catalog_identity(snapshot.entries);
        if (saved && saved->catalog != next.log.catalog) return false;
        if (!next.screen.open(snapshot, session.alternates, session.seed, session.profile)) return false;
        if (saved) {
            for (const auto& d : saved->history)
                if (!next.confirm(d.stage, d.variant) || next.screen.pick() != d.result) return false;
            if (next.log.draws != saved->draws) return false;
        }
        *this = std::move(next);
        return true;
    }

    bool confirm(std::string stage, std::string variant = {}) {
        if (!stage.empty() && variant.empty() && log.session.alternates != presentation::Alternates::Random)
            variant = "legal";
        if (!screen.choose(stage, variant)) return false;
        presentation::MenuInput input;
        input.plugged[0] = true;
        input.pressed[0] = presentation::MENU_CONFIRM;
        if (screen.tick(input) != presentation::Event::Confirm) return false;
        log.history.push_back({std::move(stage), std::move(variant), screen.pick()});
        if (log.history.back().stage.empty()) ++log.draws;
        if (log.session.alternates == presentation::Alternates::Random) ++log.draws;
        return true;
    }
};
} // namespace modes
