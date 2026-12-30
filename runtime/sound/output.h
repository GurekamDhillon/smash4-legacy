// Where the game's finished sound goes. Every 3 ms of counted time, 144 pairs of left and right at 48000 a second.
// Called on a game thread while the engine runs: copy and return. Do not wait, and never change guest memory.
// When frames are played again after going back, the same sound comes again: the receiver decides what to keep.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace sound {
constexpr int PAIRS = 144;
enum Device { TV = 0, GAMEPAD = 1 };
extern void (*sink)(Device device, const int16_t* pairs);   // nullptr: nobody listens. The game cannot tell
// Only driver::start registers this reversible per-frame observer. A window
// can replace sink with a device callback without replacing the digest.
inline decltype(sink) driver_digest = nullptr;
}
