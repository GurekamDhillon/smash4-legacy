// Reads image.bin, the game's memory at start, as recomp.py writes it: "S4IM", then for each piece its address,
// size, stored bytes and the bytes, big-endian. Anything else is refused: a wrong or cut file must not run.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ppc.h"
#include <cstdio>
#include <cstring>

namespace ppc {
// `allowed` says whether a piece may go there. Returns nullptr, or what is wrong.
inline const char* load_image(const char* path, bool (*allowed)(uint32_t at, uint32_t size) = nullptr) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return "the memory image cannot be opened";
  const char* wrong = nullptr;
  char magic[4];
  if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "S4IM", 4)) wrong = "this is not a memory image (no S4IM signature)";
  uint32_t pieces = 0;
  while (!wrong) {
    uint8_t h[12];
    const size_t got = std::fread(h, 1, 12, f);
    if (!got) { if (std::ferror(f)) wrong = "the memory image cannot be read"; else if (!pieces) wrong = "the memory image is empty"; break; }
    if (got != 12) { wrong = "the memory image is cut short"; break; }
    const auto word = [&](int i) { return (uint32_t)h[i] << 24 | (uint32_t)h[i + 1] << 16 | (uint32_t)h[i + 2] << 8 | h[i + 3]; };
    const uint32_t at = word(0), size = word(4), stored = word(8);
    if (stored > size || (uint64_t)at + size > 0x100000000ull) { wrong = "the memory image has a piece with a wrong size"; break; }
    if (allowed && !allowed(at, size)) { wrong = "the memory image has a piece where our own data goes"; break; }
    uint8_t* to = span(at, stored, true);
    if (stored && (!to || std::fread(to, 1, stored, f) != stored)) wrong = "the memory image is cut short";
    ++pieces;
  }
  std::fclose(f);
  return wrong;
}
}  // namespace ppc
