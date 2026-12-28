// SPDX-License-Identifier: GPL-3.0-or-later
// Legacy only. The resolver supplies an eligible ordinary tumble contact.
// This does not choose hitstun, collision geometry or the next action state.
#pragma once
#include <cstdint>

namespace gameplay::tech {
struct Timers {
    uint8_t trigger = 255, interval = 255, jump = 255;

    // Called once per fighter input update, including ticks with no contact.
    // The interval is the age just BEFORE this press, not a countdown.
    constexpr void advance(bool lr_pressed, bool xy_pressed) {
        if (lr_pressed) {
            interval = trigger;
            trigger = 0;
        } else if (trigger < 255) {
            ++trigger;
        }
        if (xy_pressed) jump = 0;
        else if (jump < 255) ++jump;
    }
};

enum class Surface { Floor, RightWallHug, LeftWallHug, BothWallHugs };
struct Contact { Surface surface; bool hammer = false; };
enum class Action { MissFloor, InPlace, RollForward, RollBack, MissWall, Wall, WallJump };
struct Decision {
    Action action;
    int facing;
    constexpr bool operator==(const Decision&) const = default;
};
constexpr bool valid(Contact c) {
    return c.surface >= Surface::Floor && c.surface <= Surface::BothWallHugs;
}

// NTSC 1.02 PlCo rule offsets: +250 input age, +1C lockout,
// +254 minimum roll magnitude, +70 tap jump. Facing is the actor's sign,
// not a screen direction. A wall hug flag names the collision, not its normal.
constexpr Decision decide(Timers t, Contact c, int facing, float x, float y) {
    const bool floor = c.surface == Surface::Floor;
    if (!valid(c) || c.hammer || t.trigger >= 20 || t.interval < 40 ||
        (facing != 1 && facing != -1) || !(x >= -1 && x <= 1 && y >= -1 && y <= 1))
        return {floor ? Action::MissFloor : Action::MissWall, facing};
    if (floor) {
        if (x > -.2f && x < .2f) return {Action::InPlace, facing};
        return {x * facing > 0 ? Action::RollForward : Action::RollBack, facing};
    }
    const auto action = t.jump < 20 || y >= .6625f ? Action::WallJump : Action::Wall;
    return {action, c.surface == Surface::LeftWallHug ? -1 : 1};
}
} // namespace gameplay::tech
