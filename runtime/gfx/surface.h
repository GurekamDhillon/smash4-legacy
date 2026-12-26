// How the console lays out pictures in memory: sizes, alignments and mipmap offsets of its tiled formats.
// Everything here is plain arithmetic. Checked against Cemu's results by tests/gfx. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace surface {
enum Dim : uint32_t { D1, D2, D3, CUBE, D1_ARRAY, D2_ARRAY, D2_MSAA, D2_MSAA_ARRAY };
struct Shape { uint32_t dim, width, height, depth, format, aa, mode; bool for_depth, for_screen; };
struct Level {
  uint32_t pitch, height, depth;            // in blocks for compressed formats
  uint64_t size;
  uint32_t mode, base_align, pitch_align, height_align, bits;
};
Level level(const Shape& s, uint32_t mip);
uint32_t bits(uint32_t format);             // of a pixel, or of a 4x4 block
inline bool compressed(uint32_t format) { return (format & 0x3F) >= 0x31 && (format & 0x3F) <= 0x35; }
inline bool macro_tiled(uint32_t mode) { return mode >= 4 && mode < 16; }

struct Layout { uint32_t mips, image_size, mip_size, mode, swizzle, align, pitch, offsets[13]; };
Layout layout(Shape s, uint32_t mips, uint32_t use, uint32_t swizzle);   // what GX2CalcSurfaceSizeAndAlignment fills in
}  // namespace surface
