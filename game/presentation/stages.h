// SPDX-License-Identifier: GPL-3.0-or-later
// The stage to play and its look. Both controllers move one cursor. See docs/presentation/STAGES.md.
#pragma once
#include "menu.h"
#include <algorithm>
#include <random>
#include <utility>

namespace presentation {
// One value of a stage, as its 32 bits. An export lists every value the game reads for a part,
// in file order. A value it leaves out is a value nobody compares.
struct Field {
    std::string name;
    uint32_t bits = 0;
    bool operator==(const Field&) const = default;
};
struct Geometry { std::vector<Field> collision, ledges, spawns, camera, blast; };
inline constexpr std::pair<const char*, std::vector<Field> Geometry::*> geometry_parts[] = {
    {"collision", &Geometry::collision}, {"ledges", &Geometry::ledges}, {"spawns", &Geometry::spawns},
    {"camera", &Geometry::camera}, {"blast", &Geometry::blast}};

// The first value that is not identical, such as "blast left". Empty if there is none.
inline std::string difference(const Geometry& legal, const Geometry& other) {
    for (const auto& [part, fields] : geometry_parts) {
        const auto& a = legal.*fields;
        const auto& b = other.*fields;
        for (size_t i = 0; i < std::max(a.size(), b.size()); ++i)
            if (i >= a.size() || i >= b.size() || a[i] != b[i])
                return std::string(part) + " " + (i < a.size() ? a[i].name : b[i].name);
    }
    return {};
}
// What an export lacks. Two empty parts are identical too, and would prove nothing.
inline std::string missing(const Geometry& g) {
    for (const auto& [part, fields] : geometry_parts) if ((g.*fields).empty()) return std::string("no ") + part;
    if (g.spawns.size() < 2 * PORTS) return "no spawn for every port";
    if (g.blast.size() % 4) return "not four blast boundaries";     // for each form of a stage that transforms
    return {};
}

enum class Offer { Enabled, Hidden, Disabled };     // in the menu and at random, only by ID, or not at all
enum class Alternates { Off, On, Random };          // the legal look, the players' choice, or any one on confirming

struct Alternate {
    std::string id, preview;                        // never "legal", which is the stage's own look
    Geometry geometry;
    Offer offer = Offer::Enabled;
};
struct Stage {
    std::string id, preview;
    Geometry geometry;                              // the legal one. An alternate has to be identical
    std::vector<Alternate> alternates;
    Offer offer = Offer::Enabled;
};
// The host's content. Vanilla never calls it.
struct StageCatalog {
    virtual ~StageCatalog() = default;
    virtual std::vector<Stage> stages() = 0;
};
// Without a stage it is the random entry. Without a variant that is picked at random on confirming.
struct StagePick {
    std::string stage, variant, preview;
    bool operator==(const StagePick&) const = default;
};

class StageSelect {
    struct Variant { std::string id, preview; bool hidden; };
    struct Entry { std::string id; bool hidden; std::vector<Variant> variants; };
    std::vector<Entry> entries;                     // what can be played. Empty unless a Legacy screen is open
    std::vector<std::string> refusals;
    Alternates mode = Alternates::Off;
    std::mt19937 random;                            // the same numbers on every platform
    int stage = 0, variant = 0;                     // the cursor. One past the last stage is the random entry
    StagePick picked;

    // The next place that is not hidden, around the end. There always is one.
    template<class T> static int step(const std::vector<T>& list, int at, int side, int count) {
        do at = (at + side + count) % count; while (at < int(list.size()) && list[at].hidden);
        return at;
    }
    template<class T> int at_random(const std::vector<T>& list) {
        std::vector<int> offered;
        for (int i = 0; i < int(list.size()); ++i) if (!list[i].hidden) offered.push_back(i);
        // Catalog order controls navigation. Map the seed to eligible IDs in a stable order.
        std::sort(offered.begin(), offered.end(), [&](int a, int b) { return list[a].id < list[b].id; });
        return offered[random() % offered.size()];
    }
    Event move(int side) {
        const int to = step(entries, stage, side, int(entries.size()) + 1);
        if (to == stage) return Event::None;
        stage = to;
        variant = 0;
        return Event::Preview;
    }
    Event cycle(int side) {
        if (mode != Alternates::On || stage == int(entries.size())) return Event::None;
        const auto& list = entries[stage].variants;
        const int to = step(list, variant, side, int(list.size()));
        if (to == variant) return Event::None;
        variant = to;
        return Event::Preview;
    }
    Event confirm(bool any) {
        const auto& entry = entries[any ? at_random(entries) : stage];
        const int look = mode == Alternates::Random ? at_random(entry.variants) : any ? 0 : variant;
        picked = {entry.id, entry.variants[look].id, entry.variants[look].preview};
        return Event::Confirm;
    }
    void add(const Stage& s) {
        if (s.offer == Offer::Disabled) return;
        auto why = s.preview.empty() ? "no preview" : missing(s.geometry);
        if (!why.empty()) return refusals.push_back(s.id + ": " + why);
        Entry entry{s.id, s.offer == Offer::Hidden, {{"legal", s.preview, false}}};
        for (const auto& a : s.alternates) {
            if (a.offer == Offer::Disabled) continue;
            why = a.preview.empty() ? "no preview" : difference(s.geometry, a.geometry);
            if (why.empty()) entry.variants.push_back({a.id, a.preview, a.offer == Offer::Hidden});
            else refusals.push_back(s.id + "/" + a.id + ": " + why);
        }
        entries.push_back(std::move(entry));
    }

public:
    // Starts over. Keep the same screen while the players go back to fighter select, so the cursor stays.
    // Refused without a stage to offer, or with an ID that is empty, repeated or reserved. Nothing changes then.
    bool open(StageCatalog& source, Alternates alternates, uint32_t seed, Profile profile = Profile::Legacy) {
        if (profile != Profile::Legacy && profile != Profile::Vanilla) return false;
        if (alternates < Alternates::Off || alternates > Alternates::Random) return false;
        StageSelect next;
        if (profile == Profile::Legacy) {
            const auto stages = source.stages();
            if (!distinct_ids(stages)) return false;
            for (const auto& s : stages) {
                if (!distinct_ids(s.alternates) || find_id(s.alternates, "legal") >= 0) return false;
                next.add(s);
            }
            const int end = int(next.entries.size());
            next.stage = step(next.entries, end, 1, end + 1);
            if (next.stage == end) return false;
            next.mode = alternates;
            next.random.seed(seed);
        }
        *this = std::move(next);
        return true;
    }
    // One call per menu frame until it gives Confirm or Back. The same press from both controllers is one
    // press. Two different ones in a frame do nothing, so nobody confirms a stage the other just moved to.
    Event tick(const MenuInput& input) {
        if (entries.empty()) return Event::None;
        uint32_t pressed = 0;
        for (int i = 0; i < PORTS; ++i) if (input.plugged[i]) pressed |= input.pressed[i];
        switch (pressed) {
        case MENU_LEFT: return move(-1);
        case MENU_RIGHT: return move(1);
        case MENU_NEXT: return cycle(1);
        case MENU_PREVIOUS: return cycle(-1);
        case MENU_CONFIRM: return confirm(stage == int(entries.size()));
        case MENU_RANDOM: return confirm(true);
        case MENU_CANCEL: return Event::Back;
        }
        return Event::None;
    }
    // By ID, for a cursor, a held button or a pick made elsewhere. The only way to a hidden one.
    // Without a stage it is the random entry. Without a variant it only moves the cursor.
    bool choose(const std::string& stage_id, const std::string& variant_id = "") {
        if (entries.empty()) return false;
        const int end = int(entries.size()), to = stage_id.empty() ? end : find_id(entries, stage_id);
        if (to < 0) return false;
        int look = to == stage ? variant : 0;
        if (!variant_id.empty()) {
            look = to == end ? -1 : find_id(entries[to].variants, variant_id);
            if (look < 0 || mode == Alternates::Random || (look > 0 && mode == Alternates::Off)) return false;
        }
        stage = to;
        variant = look;
        return true;
    }
    // What to show.
    StagePick view() const {
        if (entries.empty() || stage == int(entries.size())) return {};
        const auto& entry = entries[stage];
        if (mode == Alternates::Random) return {entry.id, "", entry.variants[0].preview};
        return {entry.id, entry.variants[variant].id, entry.variants[variant].preview};
    }
    // What to load after Confirm. The cursor stays where it was, also on the random entry.
    const StagePick& pick() const { return picked; }
    // The legal look of every stage in the menu, in its order, for what may follow in friendlies.
    std::vector<StagePick> offered() const {
        std::vector<StagePick> list;
        for (const auto& e : entries) if (!e.hidden) list.push_back({e.id, e.variants[0].id, e.variants[0].preview});
        return list;
    }
    // Stages and alternates left out for a missing file or another geometry, for the log.
    const std::vector<std::string>& refused() const { return refusals; }
};
} // namespace presentation
