// Plays the game one frame at a time, without a picture, sound or real controllers.
// This is the boundary between the engine and whoever tests or uses it: rollback tests, online play, the PC program.
//
//     driver::start(image, options);
//     driver::capture();                        // the start of frame driver::frame()
//     driver::step(pads);                       // one whole frame with both players' controllers
//     driver::hashes();                         // of the frame just completed
//     driver::restore(n);                       // back to the start of frame n
//
// A frame is one period of the console's screen: 1001/60000 of a second of counted time, never of a real clock.
// Frame n covers counted time n to n + 1 periods since the start, so frame numbers mean the same in every run.
// The game does not have to show a picture in each one: pictures() says how many it has asked for.
// Everything here is called from one thread, never from the game's.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../os/os.h"
#include <cstdint>
#include <string>

namespace driver {
constexpr int PLAYERS = 2;
constexpr int MOST_CAPTURES = 16;                        // older ones are dropped

struct Pads { os::Pad player[PLAYERS]; };                // player n is the console's channel n
struct Hashes {
  uint64_t memory;                                       // guest memory, of all pages marked as written
  uint64_t threads;                                      // registers, states and waits of every game thread
  uint64_t drawn;                                        // everything sent to the graphics chip during the frame
  uint64_t heard;                                        // the finished sound of the frame, TV and GamePad
  bool operator==(const Hashes&) const = default;
};
enum class Step {
  Done,                                                  // the frame is complete
  Ended,                                                 // the game called exit(), now or earlier
  Stuck,                                                 // no thread can ever run again
  Not_started
};

bool start(const char* image, const os::Options& options);   // false: said why on stderr. Can be called again
Step step(const Pads& pads);
uint64_t frame();                                        // frames completed since the start; also the next one's number
uint32_t pictures();                                     // buffer swaps the game has asked for
Hashes hashes();
uint64_t draw_hash();                                    // hashes().drawn alone, without scanning guest RAM and threads
void capture();                                          // capturing the same frame again replaces the old capture
// A standalone trial will never restore a frame before this boundary.
// Discard the entire older branch before saving the current frame. Live
// peers and rolling history checks must continue to use capture().
void capture_window_start();
bool restore(uint64_t frame);                            // false: no such capture. Later captures are gone
// Buffer guest address spans for invalidation after restore returns. Do not reenter the driver.
using RestoredRange = void (*)(void* userdata, uint32_t at, uint32_t bytes) noexcept;
bool restore(uint64_t frame, RestoredRange emit, void* userdata);
std::string threads();                                   // for a person: what every game thread is doing
}  // namespace driver
