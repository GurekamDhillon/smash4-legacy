// SPDX-License-Identifier: GPL-3.0-or-later
#include "script.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace driver {
bool Script::read(const char* path, std::string& problem) {
  static const char* const kinds[] = {"none", "gamepad", "pro", "gamecube"};
  static const char* const buttons[] = {"a", "b", "x", "y", "l", "r", "zl", "zr", "plus", "minus", "home", "up", "down", "left", "right", "sl", "sr"};
  changes.clear(); id = 0xCBF29CE484222325ull;
  std::ifstream f(path);
  std::string line;
  int number = 0;
  bool head = false;
  const auto bad = [&](const std::string& why) { problem = std::string(path) + ", line " + std::to_string(number) + ": " + why; return false; };
  const auto mix = [&](uint64_t v) { for (int i = 0; i < 8; ++i) id = (id ^ (v >> i * 8 & 255)) * 0x100000001B3ull; };
  if (!f) return bad("cannot open it");
  while (std::getline(f, line)) {
    ++number;
    if (const size_t c = line.find('#'); c != std::string::npos) line.resize(c);
    std::istringstream in(line);
    std::string first;
    if (!(in >> first)) continue;
    if (!head) {
      std::string rest, word;
      while (in >> word) rest += " " + word;
      if (first + rest != "s4 input script 1") return bad("the first line must be: s4 input script 1");
      head = true;
      continue;
    }
    in.clear(); in.str(line); in.seekg(0);
    long long frame; int player, v[6]; std::string kind, held, extra;
    if (!(in >> frame >> player >> kind >> held >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> v[5]) || in >> extra) return bad("expected: frame player kind buttons lx ly rx ry lt rt");
    if (frame < 0 || (!changes.empty() && (uint64_t)frame < changes.back().frame)) return bad("frames must go up");
    if (player < 1 || player > PLAYERS) return bad("the player must be 1 or 2");
    Change k{(uint64_t)frame, player - 1, {}};
    int which = -1;
    for (int i = 0; i < 4; ++i) if (kind == kinds[i]) which = i;
    if (which < 0) return bad("unknown controller: " + kind);
    k.pad.kind = (os::PadKind)which;
    std::istringstream names(held);
    for (std::string name; held != "none" && std::getline(names, name, '+');) {
      int b = -1;
      for (int i = 0; i < 17; ++i) if (name == buttons[i]) b = i;
      if (b < 0) return bad("unknown button: " + name);
      k.pad.buttons |= 1u << b;
    }
    for (int i = 0; i < 6; ++i) if (v[i] > 100 || v[i] < (i < 4 ? -100 : 0)) return bad("a stick or trigger is out of range");
    k.pad.left_x = (float)v[0] / 100.0f; k.pad.left_y = (float)v[1] / 100.0f; k.pad.right_x = (float)v[2] / 100.0f; k.pad.right_y = (float)v[3] / 100.0f;
    k.pad.left_trigger = (float)v[4] / 100.0f; k.pad.right_trigger = (float)v[5] / 100.0f;
    changes.push_back(k);
    mix((uint64_t)frame); mix((uint64_t)player); mix((uint64_t)which); mix(k.pad.buttons);
    for (int i : v) mix((uint64_t)(int64_t)i);
  }
  if (!head) return bad("the file is empty");
  return true;
}
// Read guarantees nondecreasing frames, including multiple changes on one
// tick. Search from the end of that tick so the last write to each pad wins.
// No mutable cursor to rewind, and no extra copy of a long input recording.
static auto after(const std::vector<Script::Change>& changes, uint64_t frame) {
  return std::upper_bound(changes.begin(), changes.end(), frame,
                          [](uint64_t f, const Script::Change& k) { return f < k.frame; });
}
os::Pad Script::player_at(uint64_t frame, int slot) const {
  if (slot < 0 || slot >= PLAYERS) return {};
  auto it = after(changes, frame);
  while (it != changes.begin()) {
    const auto& k = *--it;
    if (k.player == slot) return k.pad;
  }
  return {};
}
Pads Script::at(uint64_t frame) const {
  Pads p{};
  bool found[PLAYERS]{};
  int left = PLAYERS;
  auto it = after(changes, frame);
  while (left && it != changes.begin()) {
    const auto& k = *--it;
    if (!found[k.player]) {
      p.player[k.player] = k.pad;
      found[k.player] = true;
      --left;
    }
  }
  return p;
}
}  // namespace driver
