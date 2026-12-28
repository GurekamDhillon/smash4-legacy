// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary Legacy decisions only. The resolver supplies collision results,
// input angles and appropriate update ticks. No implicit state transitions.
#pragma once
#include <optional>
#include <limits>

namespace gameplay::ledge {
struct Site {
    bool reachable = false;
    // Another fighter has the active cliff flag, faces this side and
    // occupies a connected floor line. Not merely equal numeric IDs.
    bool occupied = false;
};
struct Contact {
    Site left{}, right{};
    bool stamina_dead = false, sandbag = false;
};
struct Holder {
    bool active;
    int facing;
    bool connected_left, connected_right;
};
constexpr void include_other(Contact& c, Holder other) {
    if (!other.active) return;
    if (other.facing == 1 && other.connected_left) c.left.occupied = true;
    if (other.facing == -1 && other.connected_right) c.right.occupied = true;
}
struct Cooldown {
    unsigned remaining = 0;
    constexpr void release() { remaining = 30; }
    constexpr void advance() { if (remaining) --remaining; }
};
constexpr int catch_facing(Contact c, Cooldown own, float main_y) {
    if (own.remaining || c.stamina_dead || c.sandbag || !(main_y > -.66f && main_y <= 1))
        return 0;
    if ((c.left.reachable && c.left.occupied) || (c.right.reachable && c.right.occupied))
        return 0;
    return c.left.reachable ? 1 : c.right.reachable ? -1 : 0;
}

enum class Action { Wait, Attack, Roll, Jump, Climb, Drop, Timeout };
enum class Variant { None, Quick, Slow };
struct Choice {
    Action action;
    Variant variant = Variant::None;
    constexpr bool releases_with_cooldown() const {
        return action == Action::Drop || action == Action::Timeout;
    }
    constexpr bool operator==(const Choice&) const = default;
};
struct Wait {
    unsigned remaining;
    bool armed = false;
    constexpr void animate() { if (remaining) --remaining; }
};
constexpr Wait enter(float percent) { return {percent < 100 ? 640u : 480u}; }
constexpr unsigned protect(unsigned existing) { return existing < 30 ? 30 : existing; }
struct Stick {
    float x = 0, y = 0;
    // Fighter-calculated atan2(y,abs(x)), in radians.
    float angle = 0;
    constexpr bool tilted() const { return x >= .25f || x <= -.25f || y >= .25f || y <= -.25f; }
};
struct Input {
    float percent;
    int facing;
    bool attack_pressed, guard_pressed, jump_requested, allow_c_roll;
    Stick main{}, secondary{};
    float previous_x = 0, previous_y = 0; // C-stick sample before this tick
};
constexpr bool valid(Input i) {
    const auto axis = [](float x){ return x >= -1 && x <= 1; };
    const auto stick = [&](Stick s){
        return axis(s.x) && axis(s.y) && s.angle >= -1.5707964f && s.angle <= 1.5707964f;
    };
    return (i.facing == -1 || i.facing == 1) && i.percent >= 0 && i.percent <= std::numeric_limits<float>::max() &&
           axis(i.previous_x) && axis(i.previous_y) && stick(i.main) && stick(i.secondary);
}
// Apply on eligible CliffWait input callbacks only. Stop after any transition.
constexpr std::optional<Choice> choose(Wait& wait, Input i) {
    if (!valid(i)) return {};
    const auto speed = i.percent < 100 ? Variant::Quick : Variant::Slow;
    if (i.attack_pressed || (i.previous_y < .6625f && i.secondary.y >= .6625f))
        return Choice{Action::Attack,speed};
    if (i.guard_pressed || (i.allow_c_roll && i.previous_x*i.facing < .8f &&
                            i.secondary.x*i.facing >= .8f))
        return Choice{Action::Roll,speed};
    if (i.jump_requested) return Choice{Action::Jump,speed};
    const bool main = i.main.tilted();
    if (!main && !i.secondary.tilted()) {
        wait.armed = true;
    } else if (wait.armed) {
        const Stick stick = main ? i.main : i.secondary;
        constexpr float limit = .8726646304130554f;
        const bool inward = stick.x*i.facing >= 0;
        if (stick.angle <= (inward ? -limit : limit)) return Choice{Action::Drop};
        if (main) return Choice{Action::Climb,speed};
    }
    return Choice{wait.remaining ? Action::Wait : Action::Timeout};
}
} // namespace gameplay::ledge
