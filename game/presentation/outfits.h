// SPDX-License-Identifier: GPL-3.0-or-later
// The fighter and outfit each port has picked. See docs/presentation/OUTFITS.md.
// Feed it committed pads, never predicted ones. A pick saves the tag's outfit, and a rewind cannot undo that.
#pragma once
#include "menu.h"
#include <algorithm>
#include <optional>
#include <utility>

namespace presentation {
enum class Team { None, Red, Blue, Green };

// One catalog slot and its three files, which are only ever handed out together. All four
// are IDs from the catalog and mean the same in every session. An empty file ID is a missing file.
struct Outfit {
    std::string id, costume, portrait, stock;
    Team color = Team::None;                  // the team it can stand for, if any
    bool complete() const { return !costume.empty() && !portrait.empty() && !stock.empty(); }
    bool operator==(const Outfit&) const = default;
};
struct Fighter {
    std::string id;
    std::vector<Outfit> outfits;
};

// The host's content and saves. It has to outlive the screen. Vanilla never calls it.
struct Catalog {
    virtual ~Catalog() = default;
    virtual std::vector<Fighter> fighters() = 0;
    virtual std::string saved(const std::string& tag, const std::string& fighter) = 0;    // an outfit ID, or empty
    virtual void save(const std::string& tag, const std::string& fighter, const std::string& outfit) = 0;
};


struct View {
    std::string focus;                        // the fighter under this port's cursor
    Outfit preview;                           // what to show, and what to load once confirmed
    bool plugged = false, confirmed = false;
    std::string tag;
    Team team = Team::None;
    bool glow = false;                        // the glow shows the team, so the outfit can be any color
    bool operator==(const View&) const = default;
};

class OutfitSelect {
    struct Port {
        int fighter = 0, outfit = 0;          // places in the catalog
        bool plugged = false, confirmed = false;
        bool chosen = false;                  // by the player and not saved yet, rather than by a tag or a mirror match
        std::optional<std::pair<int, int>> last;    // the last confirmed fighter and outfit
        std::string tag;
        Team team = Team::None;
        bool glow = false;
        bool limited() const { return team != Team::None && !glow; }    // to the team's color
    };
    Catalog* catalog = nullptr;               // null unless a Legacy screen is open
    std::vector<Fighter> fighters;
    std::array<Port, PORTS> ports{};

    // As in Melee, two players of one fighter never share an outfit outside team battles.
    bool taken(int port, const Port& p, int outfit) const {
        for (int i = 0; i < PORTS; ++i) {
            const auto& other = ports[i];
            if (i != port && (other.plugged || other.confirmed) && other.fighter == p.fighter &&
                other.outfit == outfit && (p.team == Team::None || other.team == Team::None)) return true;
        }
        return false;
    }
    // What this port can wear of its fighter, in catalog order. Share only if nothing else is left.
    std::vector<int> choices(int port, const Port& p) const {
        std::vector<int> open, shared;
        const auto& outfits = fighters[p.fighter].outfits;
        for (int i = 0; i < int(outfits.size()); ++i) {
            if (!outfits[i].complete()) continue;
            if (p.limited() && outfits[i].color != p.team) continue;
            (taken(port, p, i) ? shared : open).push_back(i);
        }
        return open.empty() ? shared : open;
    }
    bool wear(int port, Port& p, int outfit) const {
        const auto list = choices(port, p);
        if (!std::binary_search(list.begin(), list.end(), outfit)) return false;
        p.outfit = outfit;
        p.chosen = false;
        return true;
    }
    // Keep what the port has on, or take the next one it can wear.
    bool settle(int port, Port& p) const {
        const auto list = choices(port, p);
        if (list.empty()) return false;
        const auto at = std::lower_bound(list.begin(), list.end(), p.outfit);
        const int outfit = at == list.end() ? list.front() : *at;
        return outfit == p.outfit || wear(port, p, outfit);
    }
    int saved_outfit(const Port& p) const {
        if (p.tag.empty()) return -1;
        const auto& f = fighters[p.fighter];
        return find_id(f.outfits, catalog->saved(p.tag, f.id));
    }
    bool restore(int port, Port& p) const {
        const int own = saved_outfit(p);
        return (own >= 0 && wear(port, p, own)) || settle(port, p);
    }
    bool focus(int port, Port& p, int fighter) const {
        p.fighter = fighter;
        p.outfit = 0;
        p.chosen = false;
        return restore(port, p);
    }
    // The next fighter this port can dress. False if there is no other.
    bool move(int port, Port& p, int side) const {
        const int count = int(fighters.size());
        for (int i = 1; i <= count; ++i) {
            const int fighter = (p.fighter + side * i + count * i) % count;
            Port next = p;
            if (fighter == p.fighter || !focus(port, next, fighter)) continue;
            p = std::move(next);
            return true;
        }
        return false;
    }

    Event turn(int port, int side) {
        auto& p = ports[port];
        return !p.confirmed && move(port, p, side) ? Event::Preview : Event::None;
    }
    // A confirmed player can still change outfit, tag and team. Each change confirms the result.
    Event cycle(int port, int side, bool jump) {
        auto& p = ports[port];
        const auto list = choices(port, p);
        const int count = int(list.size()), by = jump ? std::max(1, count / 4) : 1;
        const int at = int(std::lower_bound(list.begin(), list.end(), p.outfit) - list.begin());
        const int outfit = list[(at + side * by + count) % count];
        if (outfit == p.outfit) return Event::None;
        p.outfit = outfit;
        p.chosen = true;
        return p.confirmed ? confirm(port) : Event::Preview;
    }
    Event confirm(int port) {
        auto& p = ports[port];
        const auto& f = fighters[p.fighter];
        p.confirmed = true;
        p.last = {p.fighter, p.outfit};
        // A tag keeps what its player chose, never what a team color or a mirror match left them with.
        if (!p.tag.empty() && !p.limited() && std::exchange(p.chosen, false))
            catalog->save(p.tag, f.id, f.outfits[p.outfit].id);
        return Event::Confirm;
    }
    Event cancel(int port) {
        auto& p = ports[port];
        if (std::exchange(p.confirmed, false)) return Event::Cancel;
        // Leaving the screen drops whatever was only being looked at.
        if (p.last) {
            Port next = p;
            next.fighter = p.last->first;
            if (wear(port, next, p.last->second)) p = std::move(next);
        }
        return Event::Back;
    }
    Event act(int port, bool plugged, uint32_t pressed) {
        auto& p = ports[port];
        const bool joined = plugged && !p.plugged;
        p.plugged = plugged;
        if (!plugged || (joined && p.confirmed)) return Event::None;
        if (joined) {
            settle(port, p);                  // the other port may have taken this outfit meanwhile
            return Event::Preview;
        }
        switch (pressed) {                    // two at once match nothing
        case MENU_LEFT: return turn(port, -1);
        case MENU_RIGHT: return turn(port, 1);
        case MENU_NEXT: return cycle(port, 1, false);
        case MENU_PREVIOUS: return cycle(port, -1, false);
        case MENU_JUMP: return cycle(port, 1, true);
        case MENU_JUMP_BACK: return cycle(port, -1, true);
        case MENU_CONFIRM: return p.confirmed ? Event::None : confirm(port);
        case MENU_CANCEL: return cancel(port);
        }
        return Event::None;
    }
    // Edits a copy, so a refused request leaves the port exactly as it was.
    template<class Edit> bool change(int port, Edit edit) {
        if (!catalog || port < 0 || port >= PORTS) return false;
        Port next = ports[port];
        if (!edit(next)) return false;
        ports[port] = std::move(next);
        if (ports[port].confirmed) confirm(port);
        return true;
    }

public:
    // Starts over. Keep the same screen while the players go to stage select and back.
    // A catalog with an empty or repeated ID, or with nothing to wear, is refused and changes nothing.
    bool open(Catalog& source, Profile profile = Profile::Legacy) {
        if (profile != Profile::Legacy && profile != Profile::Vanilla) return false;
        OutfitSelect next;
        if (profile == Profile::Legacy) {
            next.catalog = &source;
            next.fighters = source.fighters();
            if (!distinct_ids(next.fighters)) return false;
            for (const auto& f : next.fighters) if (!distinct_ids(f.outfits)) return false;
            for (int i = 0; i < PORTS; ++i) {
                next.ports[i].fighter = -1;   // so that the first one counts as the next
                if (!next.move(i, next.ports[i], 1)) return false;
            }
        }
        *this = std::move(next);
        return true;
    }
    // One call per menu frame while the screen is open. Port 0 goes first when both want the same outfit.
    Events tick(const MenuInput& input) {
        Events out{};
        if (!catalog) return out;
        for (int i = 0; i < PORTS; ++i) out[i] = act(i, input.plugged[i], input.pressed[i]);
        return out;
    }
    // By ID, for a cursor or for the other player's pick online. Without an outfit it only moves the focus.
    // A cursor that passes over other fighters does not disturb a confirmed pick.
    bool choose(int port, const std::string& fighter, const std::string& outfit = "") {
        return change(port, [&](Port& p) {
            const int f = find_id(fighters, fighter);
            if (f < 0 || p.confirmed) return false;
            if (outfit.empty()) return f == p.fighter || focus(port, p, f);
            p.fighter = f;
            const int o = find_id(fighters[f].outfits, outfit);
            if (o < 0 || !wear(port, p, o)) return false;
            p.chosen = true;
            return true;
        });
    }
    std::array<std::string, PORTS> tags() const { return {ports[0].tag, ports[1].tag}; }
    // An empty tag is a guest: nothing is read or saved for them. A tag is on one port at a time.
    bool set_tag(int port, const std::string& tag) {
        if (tag == SHARED_RULES_NAME) return false;
        for (int i = 0; i < PORTS; ++i) if (i != port && !tag.empty() && ports[i].tag == tag) return false;
        return change(port, [&](Port& p) {
            if (p.tag == tag) return true;
            p.tag = tag;
            const int own = saved_outfit(p);
            if (own < 0) return settle(port, p);
            if (wear(port, p, own)) return true;
            // This tag already has a preference. A blocked restore must not
            // save the previous guest's choice on automatic reconfirmation.
            p.chosen = false;
            // A mirror swap passes through guest, which keeps its outfit.
            // Exchange both only when each saved choice is blocked by the
            // other. Never displace a manual pick or override team colors.
            auto& other = ports[1 - port];
            if (p.fighter == other.fighter && own == other.outfit && own != p.outfit &&
                !p.limited() && !other.limited() && !other.chosen && saved_outfit(other) == p.outfit) {
                std::swap(p.outfit, other.outfit);
                if (other.confirmed) confirm(1 - port);
                return true;
            }
            return settle(port, p);
        });
    }
    // Without glow only outfits in the team's color can be worn. False if the fighter has none.
    bool set_team(int port, Team team, bool glow = false) {
        if (team < Team::None || team > Team::Green) return false;
        glow = glow && team != Team::None;
        return change(port, [&](Port& p) {
            if (p.team == team && p.glow == glow) return true;
            if (p.limited()) p.chosen = false;    // out of one color only
            p.team = team;
            p.glow = glow;
            return restore(port, p);
        });
    }
    View view(int port) const {
        if (!catalog || port < 0 || port >= PORTS) return {};
        const auto& p = ports[port];
        const auto& f = fighters[p.fighter];
        return {f.id, f.outfits[p.outfit], p.plugged, p.confirmed, p.tag, p.team, p.glow};
    }
};
} // namespace presentation
