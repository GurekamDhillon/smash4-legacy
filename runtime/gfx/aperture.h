// CPU access to a single GX2 surface slice. The caller resolves mip levels,
// bounds and guest addresses. Pitch and height are in blocks for BC formats.
// See tests/gfx/aperture.md for the reference behavior and limits.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace gfx::aperture {
struct Slice {
  uint32_t pitch, rows, bytes, mode, layer, swizzle, depth, endian;
  uint32_t thickness() const { return mode == 3 || mode == 7 || mode == 11 || mode == 13 || mode == 15 ? 4 : 1; }
  uint32_t aspect() const { return mode == 5 || mode == 9 ? 2 : mode == 6 || mode == 10 ? 4 : 1; }
  uint64_t size() const { return uint64_t(pitch) * rows * bytes; }
  // whole: also for transfer(), not only for offset()
  bool valid(bool whole = true) const {
    if (!pitch || pitch > 65536 || !rows || rows > 65536 || !std::has_single_bit(bytes) || bytes > 16 ||
        mode > 15 || layer > 65535 || swizzle > 7 || depth > 1 || endian > 3 || size() * thickness() > UINT32_MAX) return false;
    if ((endian == 1 && pitch * bytes % 2) || (endian == 2 && pitch * bytes % 4)) return false;
    if (mode < 2) return true;
    if (pitch % 8 || rows % 8) return false;
    // The 8-bit tiled aperture permutes 16 columns at a time.
    if (whole && bytes == 1 && pitch % 16) return false;
    if (mode < 4) return true;
    return pitch % (32 / aspect()) == 0 && rows % (16 * aspect()) == 0 &&
           (size() * thickness()) % 2048 == 0;
  }
};

// All addresses below are relative to the selected group of 1 or 4 slices.
// A microtile is 8x8. Its low six index bits permute x0..2 and y0..2.
inline uint32_t within(const Slice& s, uint32_t x, uint32_t y) {
  x &= 7; y &= 7;
  if (s.depth)
    return (x & 1) + 2 * (y & 1) + 2 * (x & 2) + 4 * (y & 2) + 4 * (x & 4) + 8 * (y & 4);
  if (s.bytes == 1) return x + 4 * (y & 2) + 16 * (y & 1) + 8 * (y & 4);
  // 16, 32, 64 and 128 bits put y0 at bit 3, 2, 1 and 0 respectively.
  const uint32_t insert = 16 / s.bytes;
  return (x % insert) + 2 * (x - x % insert) + (y & 1) * insert + (y & 6) * 8;
}

struct Addressing {
  Slice s;
  uint32_t swap = 0, width, height, thickness, rotation, slice;
  explicit Addressing(Slice plane) : s(plane) {
    thickness = s.thickness();
    width = 32 / s.aspect();
    height = 16 * s.aspect();
    rotation = (s.swizzle + (s.layer / thickness) * (s.mode < 12 ? 2 : 1)) & 7;
    slice = (s.layer % thickness) * 64;
    if ((s.mode >= 8 && s.mode <= 11) || s.mode >= 14) {
      // Same bank swap spacing as surface::level, with one sample per pixel.
      const uint32_t limit = 1024 / (s.bytes * thickness * s.aspect());
      swap = std::min(limit, 512 / s.bytes);
      while (swap >= 2 * s.pitch) swap >>= 1;
    }
  }

  uint32_t offset(uint32_t x, uint32_t y) const {
    if (s.mode < 2) return (y * s.pitch + x) * s.bytes;
    const uint32_t pixel = slice + within(s, x, y);
    if (s.mode < 4)
      return (((y / 8) * (s.pitch / 8) + x / 8) * thickness * 64 + pixel) * s.bytes;

    // A macro tile has eight 8x8 tiles, one per bank/pipe pair. Offset
    // addresses count bytes along a channel, with bits 8..10 selecting it.
    const uint32_t tile = (y / height) * (s.pitch / width) + x / width;
    const uint32_t channelByte = (tile * thickness * 64 + pixel) * s.bytes;
    const uint32_t pipe = ((x ^ y) >> 3) & 1;
    uint32_t bank = ((x >> 3) ^ ((y >> 5) & 1) ^ ((y >> 3) & 2)) & 3;
    if (swap) {
      const uint32_t group = ((x / width) * width / swap) & 3;
      bank ^= group ^ (group >> 1);
    }
    const uint32_t channel = (2 * bank + pipe) ^ rotation;
    return (channelByte & 255) + (channel << 8) + ((channelByte >> 8) << 11);
  }

  // A tiled 32-bit surface fits each 8x8 block in one 256-byte channel.
  // Resolve bank, pipe and layer once per block. Preserve cropped edges.
  template<bool Depth, typename F>
  void words(uint32_t columns, uint32_t rows, F visit) const {
    const Slice word{8, 8, 4, 2, 0, 0, Depth, 0};
    for (uint32_t y = 0; y < rows; y += 8) {
      uint32_t x = 0;
      for (; x + 8 <= columns && y + 8 <= rows; x += 8) {
        const uint32_t base = offset(x, y);
        for (unsigned j = 0; j < 8; ++j) {
          const size_t n = size_t(y + j) * columns + x;
          for (unsigned i = 0; i < 8; ++i)
            visit(n + i, base + 4 * within(word, i, j));
        }
      }
      for (uint32_t j = y; j < std::min(rows, y + 8); ++j)
        for (uint32_t i = x; i < columns; ++i)
          visit(size_t(j) * columns + i, offset(i, j));
    }
  }

  // The same for elements of any size, in any layout. A block of 8x8 has one bank and one pipe, so inside of it an element
  // is where `within` says, in steps of 256 bytes of one channel.
  template<typename F>
  void blocks(uint32_t columns, uint32_t rows, F visit) const {
    std::array<uint32_t, 64> inside;
    for (uint32_t i = 0; s.mode >= 2 && i < 64; ++i) {
      const uint32_t at = within(s, i & 7, i >> 3) * s.bytes;
      inside[i] = s.mode < 4 ? at : (at & 255) + ((at >> 8) << 11);
    }
    for (uint32_t y = 0; y < rows; y += 8) {
      uint32_t x = 0;
      for (; s.mode >= 2 && x + 8 <= columns && y + 8 <= rows; x += 8) {
        const uint32_t base = offset(x, y);
        for (unsigned i = 0; i < 64; ++i) visit(size_t(y + (i >> 3)) * columns + x + (i & 7), base + inside[i]);
      }
      for (uint32_t j = y; j < std::min(rows, y + 8); ++j)
        for (uint32_t i = x; i < columns; ++i)
          visit(size_t(j) * columns + i, offset(i, j));
    }
  }

  // Transfer every complete block, including row padding. The native byte
  // order is unchanged unless the caller asks to reverse 16/32-bit units.
  void transfer(uint8_t* linear, uint8_t* tiled, bool writeback) const {
    const unsigned mask = s.endian == 1 ? 1 : s.endian == 2 ? 3 : 0;
    if (s.mode < 2 && !mask) {
      if (writeback) std::memcpy(tiled, linear, s.size());
      else std::memcpy(linear, tiled, s.size());
      return;
    }
    const bool byteTile = s.bytes == 1 && s.mode >= 2;
    for (uint32_t y = 0; y < s.rows; ++y)
      for (uint32_t x = 0; x < s.pitch; ++x) {
        const uint32_t at = ((byteTile ? y ^ 2 : y) * s.pitch + (byteTile ? x ^ 8 : x)) * s.bytes;
        const uint32_t block = offset(x, y);
        for (uint32_t i = 0; i < s.bytes; ++i) {
          auto& a = linear[(at + i) ^ mask];
          auto& b = tiled[block + i];
          if (writeback) b = a; else a = b;
        }
      }
  }
};
}  // namespace gfx::aperture
