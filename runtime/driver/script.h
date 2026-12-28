// What both players hold, frame by frame, from a text file. One change per line; it holds until the next one:
//
//     s4 input script 1
//     # frame player kind      buttons      left x y   right x y   triggers l r     sticks -100 to 100, triggers 0 to 100
//     120     1      gamecube  a+up         0 0        0 0         0 0
//     126     1      gamecube  none         0 0        0 0         0 0
//
// Kinds: none gamepad pro gamecube. Buttons: a b x y l r zl zr plus minus home up down left right sl sr, or none.
// The identifier is a hash of the changes themselves, so comments, spaces and line endings do not alter it.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "driver.h"
#include <vector>

namespace driver {
struct Script {
  struct Change { uint64_t frame; int player; os::Pad pad; };
  std::vector<Change> changes;                           // in order of frame
  uint64_t id = 0;
  bool read(const char* path, std::string& problem);
  Pads at(uint64_t frame) const;                         // any frame, in any order: rollback asks for old ones
  os::Pad player_at(uint64_t frame, int slot) const;    // zero-based, for a single peer's input
};
}  // namespace driver
