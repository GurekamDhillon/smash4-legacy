// SPDX-License-Identifier: GPL-3.0-or-later
// Controls for the offline training in game/training.h. See docs/presentation/PRACTICE.md.
#pragma once
#include "menu.h"
#include "../training.h"
#include <iterator>

namespace presentation {
enum class Show { Status, Inputs, Hitboxes, Collision, Ledges, Camera, Trails, Rate };
// What only the host can change in the guest or on the screen.
struct PracticeHost {
    virtual ~PracticeHost() = default;
    virtual void percent(int port, int value) = 0;
    virtual void endless_shield(int port, bool on) = 0;
    virtual void lock_camera(bool on) = 0;
    virtual void show(Show what, bool on) = 0;
};
struct Control { const char* id; int count; };
// The rows of the practice menu. The last eight are Show, in its order.
inline constexpr Control practice_controls[] = {
    {"percent_1", 1000}, {"percent_2", 1000}, {"shield_1", 2}, {"shield_2", 2}, {"cpu_tech", 5}, {"camera_lock", 2},
    {"status", 2}, {"inputs", 2}, {"hitboxes", 2}, {"collision", 2}, {"ledges", 2}, {"camera", 2}, {"trails", 2}, {"frame_rate", 2}};

class Practice {
public:
    enum class Step { Played, Frozen, Failed, Closed };
private:
    static constexpr int ROWS = int(std::size(practice_controls)), SHIELD = 2, TECH = 4, LOCK = 5, SHOWS = 6;
    static_assert(PORTS == 2 && ROWS - SHOWS == int(Show::Rate) + 1);
    gameplay::Training* training = nullptr;    // null in a competitive or Vanilla session
    PracticeHost* host = nullptr;
    std::array<int, ROWS> values{};
    std::array<uint32_t, PORTS> before{};      // Start and Z of the last frame
    std::array<os::PadKind, PORTS> previous_kind{};
    std::array<uint32_t, PORTS> blocked{};
    bool sampled = false;
    int row = 0, slow = 0;
    bool stopped = false, guard_z = false, altered = false;

    void set(int at, int value) {
        values[at] = value;
        if (at < SHIELD) host->percent(at, value);
        else if (at < TECH) host->endless_shield(at - SHIELD, value);
        else if (at == TECH) training->state.cpu = gameplay::Tech(value);
        else if (at == LOCK) host->lock_camera(value);
        else {
            if (at == SHOWS) training->state.show_status = value;
            host->show(Show(at - SHOWS), value);
        }
        altered |= at < TECH;
    }
    // A saved position brings back its own CPU choice and status, and never the endless shield.
    void reread() {
        values[TECH] = int(training->state.cpu);
        values[SHOWS] = training->state.show_status;
        host->show(Show::Status, values[SHOWS]);
    }

public:
    // After Training::start. False in a competitive or Vanilla session, where every call here does nothing.
    bool open(gameplay::Training& trainer, PracticeHost& source, bool competitive, Profile profile = Profile::Legacy) {
        close();
        if (competitive || profile != Profile::Legacy) return false;
        training = &trainer;
        host = &source;
        reread();
        return true;
    }
    // Turns off everything that is on, so nothing of it is left for a match.
    void close() {
        if (training) for (int i = SHIELD; i < ROWS; ++i) if (i != TECH && values[i]) set(i, 0);
        *this = {};
    }
    bool opened() const { return training; }
    bool frozen() const { return stopped; }

    // Every display frame, in place of Training::step. Start freezes and goes on. While frozen Z plays one frame,
    // and held it plays slowly. The game never sees that Start, nor the Z that moved the frame.
    Step frame(driver::Pads pads, bool tech_now = false) {
        if (!training) return Step::Closed;
        bool start = false, z = false, held = false;
        for (int i = 0; i < PORTS; ++i) {
            auto& pad = pads.player[i];
            if (pad.kind == os::PadKind::None || pad.kind > os::PadKind::GameCube) pad = {};
            // A replacement may arrive holding Start or Z. Ignore each until
            // released, including the slow-step repeat while frozen.
            if (sampled && pad.kind != previous_kind[i])
                blocked[i] = pad.buttons & (os::PAD_PLUS | os::PAD_ZR);
            previous_kind[i] = pad.kind;
            blocked[i] &= pad.buttons;
            pad.buttons &= ~blocked[i];
            const uint32_t now = pad.buttons & (os::PAD_PLUS | os::PAD_ZR), fresh = now & ~before[i];
            start |= bool(fresh & os::PAD_PLUS);
            z |= bool(fresh & os::PAD_ZR);
            held |= bool(now & os::PAD_ZR);
            before[i] = now;
        }
        sampled = true;
        if (start) {
            stopped = !stopped;
            guard_z = true;
        }
        constexpr int wait = 20, every = 4;
        slow = stopped && held && !start ? slow + 1 : 0;
        if (z) slow = 0;
        if (!held && !stopped) guard_z = false;
        if (stopped && (start || !(z || (slow >= wait && (slow - wait) % every == 0)))) return Step::Frozen;
        for (auto& pad : pads.player) pad.buttons &= ~(os::PAD_PLUS | (guard_z ? os::PAD_ZR : 0u));
        return training->practice(pads, 1, tech_now) ? Step::Played : Step::Failed;
    }
    // Training replays pads alone. After a changed percent or shield it could not reach the same position
    // again and would lose the session, so saving waits until the drill restarts or an older slot is loaded.
    bool save(unsigned slot) { return training && !altered && training->save(slot); }
    gameplay::Training::Loaded load(unsigned slot) {
        using Loaded = gameplay::Training::Loaded;
        if (!training) return Loaded::Missing;
        const std::array<int, 2> shields{values[SHIELD], values[SHIELD + 1]};
        for (int i = 0; i < 2; ++i) if (shields[i]) host->endless_shield(i, false);
        const auto result = training->load(slot);
        if (result == Loaded::Missing) {
            for (int i = 0; i < 2; ++i) if (shields[i]) host->endless_shield(i, true);
            return result;
        }
        values[SHIELD] = values[SHIELD + 1] = 0;
        if (result == Loaded::Failed) return result;
        // Slots cannot contain manual damage overrides. Clear only the
        // control values, without writing over the restored fighter state.
        values[0] = values[1] = 0;
        altered = false;
        reread();
        return result;
    }

    // The practice menu. Left and right change a value, and L and R change a percent by ten.
    Event tick(const MenuInput& input) {
        if (!training) return Event::None;
        uint32_t pressed = 0;
        for (int i = 0; i < PORTS; ++i) if (input.plugged[i]) pressed |= input.pressed[i];
        const auto change = [&](int by) {
            const int count = practice_controls[row].count;
            set(row, (values[row] + by + count) % count);
            return Event::Preview;
        };
        switch (pressed) {
        case MENU_UP: row = (row + ROWS - 1) % ROWS; return Event::Preview;
        case MENU_DOWN: row = (row + 1) % ROWS; return Event::Preview;
        case MENU_LEFT: return change(-1);
        case MENU_RIGHT: return change(1);
        case MENU_JUMP: return row < SHIELD ? change(10) : Event::None;
        case MENU_JUMP_BACK: return row < SHIELD ? change(-10) : Event::None;
        case MENU_CANCEL: return Event::Back;
        }
        return Event::None;
    }
    const char* view() const { return training ? practice_controls[row].id : ""; }
    int value(const std::string& id) const {
        for (int i = 0; training && i < ROWS; ++i) if (id == practice_controls[i].id) return values[i];
        return -1;
    }
};
} // namespace presentation
