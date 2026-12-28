// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace gameplay::evade {
// Reached interrupt slots only, not predictions from controller state.
// Guard includes GuardOn and GuardReflect. GuardOff is spot-only.
enum class Window { None, Wait, Guard, GuardOff };
enum class Request { None, Spot, Forward, Back };
struct Snapshot {
    Window window = Window::None;
    uint8_t age_x = 255, age_y = 255; // active_timer.lstick, not action age
    bool held_lr = false; // resolved shoulder bit, relevant only to Wait
};

constexpr Request select(Snapshot s, int facing, float x, float y, float cx, float cy) {
    if ((facing != 1 && facing != -1) || !(x >= -1 && x <= 1 && y >= -1 && y <= 1 &&
        cx >= -1 && cx <= 1 && cy >= -1 && cy <= 1)) return Request::None;
    const bool down = y <= -.7f && s.age_y < 4;
    if (s.window == Window::Wait)
        return s.held_lr && down ? Request::Spot : Request::None;
    if (s.window != Window::Guard && s.window != Window::GuardOff) return Request::None;
    // Guard spot precedes roll. C-stick checks are levels without age tests.
    if (down || cy <= -.7f) return Request::Spot;
    if (s.window != Window::Guard) return Request::None;
    if (s.age_x >= 4 || (x > -.7f && x < .7f)) x = cx;
    if (x > -.7f && x < .7f) return Request::None;
    return x * facing >= 0 ? Request::Forward : Request::Back;
}
} // namespace gameplay::evade
