// SPDX-License-Identifier: GPL-3.0-or-later
#include "surface.h"
#include <algorithm>
#include <bit>

namespace surface {
// Tile modes: 0 and 1 are lines. 2 and 3 are small 8x8 tiles. The rest group tiles over memory channels and banks.
// Thick tiles hold 4 slices.
constexpr uint32_t PIPES = 2, BANKS = 4, INTERLEAVE = 256, SPLIT = 2048, ROW = 2048, SWAP = 256;
static uint32_t up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }
static uint32_t pow2(uint32_t v) { return std::bit_ceil(std::max(v, 1u)); }
static uint32_t round0(uint32_t v) { return v ? pow2(v) : 1; }
static bool thick(uint32_t m) { return m == 3 || m == 7 || m == 11 || m == 13 || m == 15; }
static bool thick_macro(uint32_t m) { return thick(m) && m != 3; }
static bool swapped_banks(uint32_t m) { return (m >= 8 && m <= 11) || m == 14 || m == 15; }
static uint32_t aspect(uint32_t m) { return m == 5 || m == 9 ? 2 : m == 6 || m == 10 ? 4 : 1; }

uint32_t bits(uint32_t format) {
  static const uint8_t table[64] = {
    0, 8, 8, 8, 0, 16, 16, 16, 16, 16, 16, 16, 16, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 64, 64, 64, 64,
    64, 0, 128, 128, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 64, 128, 128, 64, 128};
  return table[format & 63];
}

// Some modes cannot hold multisampled, depth or very wide data, so the hardware library swaps them
static uint32_t allowed(uint32_t m, uint32_t bpp, uint32_t samples, bool depth) {
  const uint32_t per_split = SPLIT / (8 * bpp);
  const bool plain = samples > 1 || depth || (thick(m) ? 4 : samples) / per_split > 1;
  switch (m) {
    case 2: return samples > 1 ? 4 : 2;
    case 3: return samples == 2 || samples == 4 ? 7 : samples > 1 || depth ? 2 : 3;
    case 7: return plain ? 4 : 7;
    case 11: return plain ? 8 : 11;
    case 13: return plain ? 12 : 13;
    case 15: return plain ? 14 : 15;
    default: return m;
  }
}
// Mipmaps too small for a group of tiles use single tiles
static uint32_t mip_mode(uint32_t m, uint32_t bpp, uint32_t w, uint32_t h, uint32_t slices, uint32_t samples, bool depth) {
  m = allowed(m, bpp, samples, depth);
  if (m >= 8 && m <= 11) m -= 4;
  if (m == 14 || m == 15) m -= 2;
  const uint32_t tile = samples * bpp * 8 * (thick(m) ? 4 : 1);
  if (macro_tiled(m) && (round0(w) < std::max(1u, INTERLEAVE / tile) * 8 * BANKS / aspect(m) || round0(h) < 8 * PIPES * aspect(m))) m = thick(m) ? 3 : 2;
  if (round0(slices) < 4) m = m == 3 ? 2 : m == 7 ? 4 : m == 13 ? 12 : m;
  return allowed(m, bpp, samples, depth);
}

struct Align { uint32_t base, pitch, height; };
static Align small_align(uint32_t m, uint32_t bpp, uint32_t samples, bool screen) {
  const uint32_t p = std::max(8u, INTERLEAVE / bpp / samples / (thick(m) ? 4 : 1));
  return {INTERLEAVE, screen ? up(p, 32) : p, 8};
}
static Align macro_align(uint32_t m, uint32_t bpp, uint32_t samples) {
  const uint32_t t = thick(m) ? 4 : 1, w = 8 * BANKS / aspect(m), h = 8 * PIPES * aspect(m);
  Align a{0, std::max(w, w * (INTERLEAVE / bpp / (8 * t) / samples)), h};
  a.base = t == 1 ? std::max(samples * bpp * h * w / 8, samples * h * bpp * a.pitch / 8) : std::max(INTERLEAVE, h * bpp * a.pitch / 2);
  a.base /= std::max(1u, t * samples * bpp * 8 / SPLIT);
  return a;
}
static uint32_t swap_width(uint32_t m, uint32_t bpp, uint32_t samples, uint32_t pitch) {
  if (!swapped_banks(m)) return 0;
  const uint32_t split = std::max(1u, samples / (SPLIT / (8 * bpp)));
  if (thick(m)) samples = 4;
  const uint32_t want = std::max(SWAP / 2 / bpp, 1u) * 8 * BANKS, most = PIPES * BANKS * ROW / (samples * aspect(m) * PIPES * bpp / split);
  uint32_t w = most >= want ? std::max(want, INTERLEAVE * 8 * BANKS / (samples * 8 * bpp / split)) : most;
  while (w >= 2 * pitch) w >>= 1;
  return w;
}

Level level(const Shape& s, uint32_t mip) {
  Level r{};
  const uint32_t block = compressed(s.format) ? 4 : 1, samples = 1u << s.aa;
  const bool flat = s.dim == D1 || s.dim == D1_ARRAY;
  uint32_t w = s.width >> mip, h = flat ? 1 : std::max(s.height >> mip, 1u);
  uint32_t slices = s.dim == D3 ? std::max(s.depth >> mip, 1u) : s.dim == CUBE ? std::max(s.depth, 6u) : s.dim == D1 || s.dim == D2 || s.dim == D2_MSAA ? 1 : s.depth;
  r.bits = bits(s.format);
  if (s.mode == 16) {                       // packed lines with no alignment
    r.pitch = std::max((w + block - 1) / block, 1u); r.height = std::max((h + block - 1) / block, 1u); r.depth = slices;
    r.size = (uint64_t)r.bits * samples * r.depth * r.height * r.pitch >> 3;
    r.base_align = r.pitch_align = r.height_align = 1;
    return r;
  }
  if (!r.bits) return r;
  w = std::max(w, 1u);
  if (block == 4) {
    w = mip ? pow2(w) / 4 : up(w, 4) / 4; h = mip ? pow2(h) / 4 : up(h, 4) / 4;
    w = std::max(w, 1u); h = std::max(h, 1u);
  }
  const uint32_t wanted = s.mode & 15, bpp = r.bits;
  uint32_t m = mip ? mip_mode(wanted, bpp, w, h, slices, samples, s.for_depth) : allowed(wanted, bpp, samples, s.for_depth);
  // Mipmaps are padded to powers of two
  const uint32_t w2 = mip ? round0(w) : w, h2 = mip ? round0(h) : h, s2 = mip && s.dim != CUBE ? round0(slices) : slices;
  Align a;
  if (macro_tiled(m)) {
    if (m != wanted && mip && thick_macro(wanted) && !thick(m)) {
      a = macro_align(wanted, bpp, samples);
      if (w2 < a.pitch * std::max(INTERLEAVE / 8 / bpp, 1u) || h2 < a.height) m = 2;
    }
  }
  if (m < 2) {
    a = m ? Align{INTERLEAVE, std::max(64u, 8 * INTERLEAVE / bpp), 1} : Align{1, 1, 1};
    if (s.for_screen) a.pitch = up(a.pitch, 32);
  } else if (m < 4) {
    if (m == 3 && mip && s2 < 4) m = 2;
    a = small_align(m, bpp, samples, s.for_screen);
  } else {
    a = macro_align(m, bpp, samples);
    a.pitch = std::max(a.pitch, swap_width(m, bpp, samples, w));
    if (m == 7 && mip && s2 < 4) m = 4;
  }
  const uint32_t t = thick(m) ? 4 : 1;
  r.pitch = up(w2, a.pitch); r.height = up(h2, a.height); r.depth = s2;
  const bool first_cube = s.dim == CUBE && (!mip || slices <= 1);        // the first level keeps its 6 faces
  if (s.dim == CUBE && (!first_cube || t > 1)) r.depth = round0(r.depth);
  if (t > 1) r.depth = up(r.depth, t);
  r.size = ((uint64_t)r.height * r.pitch * r.depth * bpp * samples * (m < 2 ? samples : 1) + 7) / 8;
  r.mode = m; r.base_align = a.base; r.pitch_align = a.pitch; r.height_align = a.height;
  return r;
}

Layout layout(Shape s, uint32_t mips, uint32_t use, uint32_t swizzle) {
  Layout r{};
  const bool special = s.mode == 32, choose = s.mode == 0 || special;     // 0: whatever is best
  bool chosen = false;
  if (choose) {
    if (s.dim == D1 && !(use & 4) && !s.aa) s.mode = 1;
    else { s.mode = s.dim == D3 && !(use & 2) ? 7 : 4; chosen = true; }
  }
  uint32_t longest = std::max(s.width, s.height);
  if (s.dim == D3) longest = std::max(longest, s.depth);
  r.mips = mips <= 1 ? 1 : std::min<uint32_t>(mips, (uint32_t)std::bit_width(longest));
  r.swizzle = (swizzle & 0xFF00FFFF) | (macro_tiled(s.mode) ? 0xD0000 : 0);
  Level l = level(s, 0);
  if (chosen) {
    if (l.mode != s.mode) { s.mode = l.mode; l = level(s, 0); }
    const uint32_t shift = special && compressed(s.format) ? 2 : 0;
    if (s.width < l.pitch_align << shift && s.height < l.height_align << shift) { s.mode = s.mode == 7 ? 3 : 2; l = level(s, 0); }
    if (!macro_tiled(s.mode)) r.swizzle &= 0xFF00FFFF;
  }
  r.mode = s.mode; r.image_size = (uint32_t)l.size; r.align = l.base_align; r.pitch = l.pitch;
  uint32_t last = s.mode, before = (uint32_t)l.size, first = 0;
  for (uint32_t i = 1; i < r.mips; ++i) {
    l = level(s, i);
    uint32_t pad = 0;
    if (macro_tiled(last) && !macro_tiled(l.mode)) {      // from here on the swizzle no longer applies
      r.swizzle = (r.swizzle & 0xFF00FFFF) | i << 16;
      last = l.mode;
      if (i > 1) pad = r.swizzle & 0xFFFF;
    }
    if (l.base_align) pad += (l.base_align - before % l.base_align) % l.base_align;
    if (i == 1) first = pad + before; else if (i - 1 < 13) r.offsets[i - 1] = pad + before + (i > 2 ? r.offsets[i - 2] : 0);
    before = (uint32_t)l.size;
  }
  r.mip_size = r.mips > 1 ? before + (r.mips > 2 ? r.offsets[r.mips - 2] : 0) : 0;
  r.offsets[0] = first;
  if (s.format == 0x81) {                                 // video: the color half follows
    r.offsets[0] = up(r.image_size, std::max(r.align, 1u));
    r.image_size = r.offsets[0] + (r.image_size >> 1);
  }
  return r;
}
}  // namespace surface
