// SPDX-License-Identifier: GPL-3.0-or-later
// Each player's own settings and the shared movement rules. See docs/presentation/OPTIONS.md.
#pragma once
#include "menu.h"
#include <algorithm>
#include <bit>
#include <map>
#include <optional>
#include <sstream>

namespace presentation {
enum class Page { Controls, Assist, Rules };
struct Option {
    const char* id;
    Page page;
    uint8_t count, standard;    // values 0 to count - 1
};
// On the Controls page each button of the controller acts as one of the same eight.
inline constexpr uint32_t remappable[] = {os::PAD_A, os::PAD_B, os::PAD_X, os::PAD_Y, os::PAD_L, os::PAD_R, os::PAD_ZL, os::PAD_ZR};
inline constexpr Option options[] = {
    {"a", Page::Controls, 8, 0}, {"b", Page::Controls, 8, 1}, {"x", Page::Controls, 8, 2}, {"y", Page::Controls, 8, 3},
    {"l", Page::Controls, 8, 4}, {"r", Page::Controls, 8, 5}, {"zl", Page::Controls, 8, 6}, {"zr", Page::Controls, 8, 7},
    {"manual_landing", Page::Assist, 2, 0}, {"buffer", Page::Assist, 11, 0}, {"rumble", Page::Assist, 2, 1},
    {"jump_grab", Page::Rules, 2, 0}, {"jump_up_smash", Page::Rules, 2, 0}, {"glide_toss", Page::Rules, 2, 0},
    {"teeter_cancel", Page::Rules, 2, 0}, {"taunt_cancel", Page::Rules, 2, 0}};
constexpr int OPTIONS = int(std::size(options)), LANDING = 8, BUFFER = 9, RUMBLE = 10, RULES = 11;

// What one seat plays with. The defaults are a guest's.
struct PlayerSettings {
    std::string tag;                            // empty for a guest
    std::array<uint8_t, std::size(remappable)> buttons{0, 1, 2, 3, 4, 5, 6, 7};     // what each of remappable acts as
    uint8_t buffer = 0;
    bool manual_landing = false, rumble = true;
    bool operator==(const PlayerSettings&) const = default;
};
// Everything the host needs from the options for one match, as a value. Later menu edits do not reach it.
struct MatchSettings {
    std::array<PlayerSettings, PORTS> players;
    uint8_t cancel_switches = 0;                // the shared rules, one bit each from RULES on
    bool operator==(const MatchSettings&) const = default;

    // Before a match. The descriptor is what both sides agree on, and Hero's adapter starts from it.
    bool apply(mu_net::SessionDescriptor& session) const {
        if (session.profile != Profile::Legacy) return false;
        session.manual_l_cancel = 0;
        session.cancel_switches = cancel_switches;
        for (int i = 0; i < PORTS; ++i) {
            session.action_buffer[i] = players[i].buffer;
            session.manual_l_cancel |= uint8_t(players[i].manual_landing << i);
        }
        return true;
    }
    // For the local player's pad in a match, before it is packed or sent. Menus read the pad as it is,
    // so no mapping can lock a player out of them.
    os::Pad remap(int port, const os::Pad& pad) const {
        if (port < 0 || port >= PORTS) return pad;
        // A missing controller holds nothing, whatever its last report said.
        if (pad.kind == os::PadKind::None) return {};
        const auto& to = players[port].buttons;
        os::Pad out = pad;
        for (uint32_t button : remappable) out.buttons &= ~button;
        for (int i = 0; i < int(std::size(remappable)); ++i) if (pad.buttons & remappable[i]) out.buttons |= remappable[to[i]];
        // The analog travel of a trigger goes where its click goes, or nowhere.
        const auto travel = [&](int trigger) {
            return std::max(to[4] == trigger ? pad.left_trigger : 0.f, to[5] == trigger ? pad.right_trigger : 0.f);
        };
        out.left_trigger = travel(4);
        out.right_trigger = travel(5);
        return out;
    }
};

// Whose edits the last save could not write. They still apply, and the next save tries them again.
struct Unsaved {
    std::array<bool, PORTS> players{};          // by the seat that holds the tag
    bool rules = false;                         // the page for both
    bool elsewhere = false;                     // a tag that no seat holds
    bool any() const { return players != std::array<bool, PORTS>{} || rules || elsewhere; }
    bool operator==(const Unsaved&) const = default;
};

// The host's files. One text per name. Vanilla never calls it.
struct OptionStore {
    virtual ~OptionStore() = default;
    virtual std::string load(const std::string& name) = 0;    // empty if there is none
    virtual bool save(const std::string& name, const std::string& text) = 0;
};
struct OptionView {
    Page page = Page::Controls;
    std::string id;
    int value = 0;
    bool operator==(const OptionView&) const = default;
};

class OptionsMenu {
    using Values = std::array<uint8_t, OPTIONS>;
    static constexpr int SHARED = PORTS;                       // the rules are a set of their own, after the players'
    struct Set {
        std::string name;
        Values values{}, saved = values;
        bool failed = false;
        bool changed() const { return values != saved; }
    };
    struct Cursor { int row = 0, age = 0; uint32_t held = 0; };
    OptionStore* store = nullptr;                              // null unless a Legacy session is open
    std::array<Set, PORTS + 1> sets{};
    std::array<Cursor, PORTS> cursors{};
    std::map<std::string, Set> pending; // edits and their saved baseline follow the tag

    static bool valid_names(const std::array<std::string, PORTS>& names) {
        for (int i = 0; i < PORTS; ++i) {
            if (names[i] == SHARED_RULES_NAME) return false;
            for (int j = 0; j < i; ++j) if (!names[i].empty() && names[i] == names[j]) return false;
        }
        return true;
    }

    static bool belongs(int set, int row) { return (row >= RULES) == (set == SHARED); }
    static Values standard() {
        Values v{};
        for (int i = 0; i < OPTIONS; ++i) v[i] = options[i].standard;
        return v;
    }
    static std::string write(int set, const Values& values) {
        std::string text = "s4-options-1\n";
        for (int i = 0; i < OPTIONS; ++i)
            if (belongs(set, i)) text += std::string(options[i].id) + " " + std::to_string(values[i]) + "\n";
        return text;
    }
    // All or nothing: a damaged file gives the standard settings, never half of its own.
    static Values read(int set, const std::string& text) {
        Values v = standard();
        std::istringstream in(text);
        std::string word;
        in >> word;
        for (int i = 0, value = 0; i < OPTIONS; ++i) {
            if (!belongs(set, i)) continue;
            if (!(in >> word >> value) || word != options[i].id || value < 0 || value >= options[i].count) return standard();
            v[i] = uint8_t(value);
        }
        return write(set, v) == text ? v : standard();
    }

    Set& owner(int port, int row) { return sets[row < RULES ? port : SHARED]; }
    bool put(int port, int row, int value) {
        auto& set = owner(port, row);
        if (set.values[row] == value) return false;
        set.values[row] = uint8_t(value);
        if (!set.changed()) set.failed = false;
        return true;
    }
    // A held direction repeats after a moment, faster with Z. Switches with two values do not flicker.
    uint32_t presses(int port, const MenuInput& input) {
        auto& c = cursors[port];
        constexpr uint32_t sides = MENU_UP | MENU_DOWN | MENU_LEFT | MENU_RIGHT;
        const uint32_t held = input.held[port] & sides, pressed = input.pressed[port];
        if (input.initial[port] || pressed || held != c.held || !std::has_single_bit(held)) {
            c.age = 0;
            // Only a fresh directional edit on this screen can start repeats.
            // A reconnect or a controller swap may arrive with the stick held.
            c.held = pressed == held ? held : 0;
            // Require a fresh A with just Z held. Ignore held chords on reconnect.
            if (pressed == MENU_CONFIRM && input.held[port] == (MENU_FAST | MENU_CONFIRM))
                return MENU_FAST | MENU_CONFIRM;
            return pressed;
        }
        if ((held & (MENU_LEFT | MENU_RIGHT)) && options[c.row].count == 2) return 0;
        constexpr int wait = 24;
        const int every = input.held[port] & MENU_FAST ? 2 : 6;
        return ++c.age >= wait && (c.age - wait) % every == 0 ? held : 0;
    }
    // The rows of a page follow each other, so moving past its end leads to the next one.
    Event act(int port, uint32_t pressed, const Values& shared_before) {
        auto& row = cursors[port].row;
        const auto& at = options[row];
        const int value = row < RULES ? sets[port].values[row] : shared_before[row];
        switch (pressed) {
        case MENU_UP: row = (row + OPTIONS - 1) % OPTIONS; return Event::Preview;
        case MENU_DOWN: row = (row + 1) % OPTIONS; return Event::Preview;
        case MENU_JUMP:
        case MENU_JUMP_BACK: {
            const auto to = Page((int(at.page) + (pressed == MENU_JUMP ? 1 : 2)) % 3);
            for (row = 0; options[row].page != to; ) ++row;
            return Event::Preview;
        }
        case MENU_LEFT: return put(port, row, (value + at.count - 1) % at.count) ? Event::Preview : Event::None;
        case MENU_RIGHT: return put(port, row, (value + 1) % at.count) ? Event::Preview : Event::None;
        case MENU_NEXT: return put(port, row, at.standard) ? Event::Preview : Event::None;
        case MENU_FAST | MENU_CONFIRM:
        case MENU_PREVIOUS: {
            const auto& saved = owner(port, row).saved;
            bool any = false;
            for (int i = 0; i < OPTIONS; ++i) if (options[i].page == at.page)
                any |= put(port, i, pressed == MENU_PREVIOUS ? options[i].standard : saved[i]);
            return any ? Event::Preview : Event::None;
        }
        case MENU_CANCEL: return Event::Back;
        }
        return Event::None;
    }

public:
    OptionsMenu() { for (auto& set : sets) set.values = set.saved = standard(); }

    // One name per player, such as a tag, so settings follow the player and not the port. An empty name is
    // a guest, who starts from the standard settings and saves nothing. "rules" holds the shared page.
    bool open(OptionStore& source, const std::array<std::string, PORTS>& names, Profile profile = Profile::Legacy) {
        if (profile != Profile::Legacy && profile != Profile::Vanilla) return false;
        if (!valid_names(names)) return false;
        OptionsMenu next;
        if (profile == Profile::Legacy) {
            next.store = &source;
            for (int i = 0; i <= SHARED; ++i) {
                auto& set = next.sets[i];
                set.name = i == SHARED ? SHARED_RULES_NAME : names[i];
                if (!set.name.empty()) set.values = set.saved = read(i, source.load(set.name));
            }
        }
        *this = std::move(next);
        return true;
    }
    // Switch both seats together. A seat swap must see the old pair intact,
    // and an unsuccessful save must survive a detour through guest play.
    bool bind_players(const std::array<std::string, PORTS>& names) {
        if (!store || !valid_names(names)) return false;
        if (sets[0].name == names[0] && sets[1].name == names[1]) return true;
        auto next = sets;
        for (int i = 0; i < PORTS; ++i) {
            const auto& name = names[i];
            const auto& old = sets[i];
            if (old.name == name) continue;
            if (old.changed() && !old.name.empty() && std::find(names.begin(), names.end(), old.name) == names.end())
                pending[old.name] = old;
            cursors[i] = {};
            next[i] = {name, standard()};
            if (name.empty()) continue;
            const auto active = std::find_if(sets.begin(), sets.begin() + PORTS,
                [&](const Set& s) { return s.name == name; });
            if (active != sets.begin() + PORTS) next[i] = *active;
            else if (auto saved = pending.extract(name)) next[i] = std::move(saved.mapped());
            else next[i].values = next[i].saved = read(i, store->load(name));
        }
        sets = std::move(next);
        return true;
    }
    // Compute both players' requests from the same visible values. Apply
    // them in port order so the later port wins a toggle vs. reset.
    Events tick(const MenuInput& input) {
        Events out{};
        if (!store) return out;
        const Values shared_before = sets[SHARED].values;
        for (int i = 0; i < PORTS; ++i) if (input.plugged[i]) out[i] = act(i, presses(i, input), shared_before);
            else cursors[i].age = 0, cursors[i].held = 0;
        if (std::find(out.begin(), out.end(), Event::Back) != out.end()) {
            // Either player can close Options while the other is scrolling.
            for (auto& cursor : cursors) cursor.held = 0, cursor.age = 0;
            save();
        }
        return out;
    }
    // By the tags on the screen. They can be ahead of these seats until Options opens again.
    Unsaved unsaved(const std::array<std::string, PORTS>& tags) const {
        Unsaved out;
        const auto add = [&](const Set& set) {
            if (!set.failed || !set.changed()) return;
            const auto at = std::find(tags.begin(), tags.end(), set.name);
            (at == tags.end() ? out.elsewhere : out.players[size_t(at - tags.begin())]) = true;
        };
        for (int i = 0; i < PORTS; ++i) add(sets[i]);
        for (const auto& entry : pending) add(entry.second);
        out.rules = sets[SHARED].failed && sets[SHARED].changed();
        return out;
    }
    Unsaved unsaved() const { return unsaved({sets[0].name, sets[1].name}); }
    bool save_failed() const { return unsaved().any(); }
    // False if the storage failed. The settings still apply, and the next call tries again.
    bool save() {
        if (!store) return true;
        const auto persist = [&](int i, Set& set) {
            set.failed = set.changed() && !set.name.empty() && !store->save(set.name, write(i, set.values));
            if (!set.failed) set.saved = set.values;
            return !set.failed;
        };
        for (int i = 0; i <= SHARED; ++i) persist(i, sets[i]);
        for (auto it = pending.begin(); it != pending.end();) {
            if (persist(0, it->second)) it = pending.erase(it);
            else ++it;
        }
        return !save_failed();
    }
    OptionView view(int port) const {
        if (!store || port < 0 || port >= PORTS) return {};
        const int row = cursors[port].row;
        return {options[row].page, options[row].id, *value(port, options[row].id)};
    }
    std::optional<int> value(int port, const std::string& id) const {
        if (port < 0 || port >= PORTS) return {};
        for (int i = 0; i < OPTIONS; ++i) if (options[i].id == id) return sets[i < RULES ? port : SHARED].values[i];
        return {};
    }

    // What a match started now would use, edits that are not saved yet included. Nothing in Vanilla.
    std::optional<MatchSettings> snapshot() const {
        if (!store) return {};
        MatchSettings out;
        for (int i = 0; i < PORTS; ++i) {
            const auto& from = sets[i].values;
            auto& to = out.players[i];
            to.tag = sets[i].name;
            std::copy_n(from.begin(), to.buttons.size(), to.buttons.begin());
            to.buffer = from[BUFFER];
            to.manual_landing = from[LANDING];
            to.rumble = from[RUMBLE];
        }
        for (int i = RULES; i < OPTIONS; ++i) out.cancel_switches |= uint8_t(sets[SHARED].values[i] << (i - RULES));
        return out;
    }
    // The same calls on the settings as they are now. In Vanilla neither touches anything.
    bool apply(mu_net::SessionDescriptor& session) const {
        const auto now = snapshot();
        return now && now->apply(session);
    }
    os::Pad remap(int port, const os::Pad& pad) const {
        const auto now = snapshot();
        return now ? now->remap(port, pad) : pad;
    }
    bool rumble(int port) const { return store && port >= 0 && port < PORTS && sets[port].values[RUMBLE]; }
};
} // namespace presentation
