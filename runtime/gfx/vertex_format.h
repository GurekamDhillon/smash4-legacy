// Vertex attribute formats of GX2InitFetchShaderEx: a type in the low byte, then integer 0x100, signed 0x200, scaled 0x800.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../ppc/ppc.h"
#include "color_format.h"
#include <array>
#include <cstdint>

namespace gfx {
struct VertexFormat {
  uint8_t parts = 0, bits = 0;                  // bits of one part. 10: three of 10 and one of 2
  bool real = false, integer = false, sign = false, scaled = false;
  // Integer parts stay integers. Scaled ones become floats of the same size, plain ones 0 to 1 or -1 to 1.
  static VertexFormat of(uint32_t format) {
    struct Type { uint8_t parts, bits; bool real; };
    static constexpr Type types[] = {{1, 8, false}, {0, 0, false}, {1, 16, false}, {1, 16, true}, {2, 8, false}, {1, 32, false}, {1, 32, true},
        {2, 16, false}, {2, 16, true}, {0, 0, false}, {4, 8, false}, {4, 10, false}, {2, 32, false}, {2, 32, true}, {4, 16, false}, {4, 16, true},
        {3, 32, false}, {3, 32, true}, {4, 32, false}, {4, 32, true}};
    if ((format & 255) >= std::size(types) || (format & ~0xBFFu)) return {};
    const auto t = types[format & 255];
    VertexFormat f{t.parts, t.bits, t.real, (format & 0x100) != 0, (format & 0x200) != 0, (format & 0x800) != 0};
    if (f.real ? f.integer || f.sign : f.integer && f.scaled) return {};
    if (!f.real && f.bits == 32 && !f.integer) return {};
    return f;
  }
  // Whether the bytes of a part are in the processor's order. 0: never, 1: swapped in twos, 2: in fours, 3: as the type needs.
  bool swapped(uint32_t endian) const { return bits == 8 ? false : bits == 16 ? endian == 1 || endian == 3 : endian >= 2; }
  // Which byte of a group of four 8-bit parts is the first one: xor this with the part's number.
  static unsigned flip(uint32_t endian) { return endian == 1 ? 1 : endian == 2 ? 3 : 0; }
  bool supports(uint32_t endian) const {
    if (!parts || endian > 3) return false;
    if (bits == 8) return flip(endian) < parts;
    return bits == 16 ? endian != 2 : endian != 1;
  }
  // One part as the register holds it.
  float read(const uint8_t* p, unsigned part, uint32_t endian) const {
    uint32_t v = 0;
    unsigned width = bits, at = 0;
    if (bits == 8) v = p[part ^ flip(endian)];
    else if (bits == 16) { p += part * 2; v = swapped(endian) ? p[0] << 8 | p[1] : p[1] << 8 | p[0]; }
    else {
      if (bits == 32) p += part * 4;
      for (unsigned i = 0; i < 4; ++i) v |= uint32_t(p[i]) << (swapped(endian) ? 24 - 8 * i : 8 * i);
      if (bits == 10) { width = part == 3 ? 2 : 10; at = part * 10; v = v >> at & ((1u << width) - 1); }
    }
    if (real) return bits == 32 ? std::bit_cast<float>(v) : color::widen(v, 10, true);
    const int32_t s = sign ? int32_t(v << (32 - width)) >> (32 - width) : int32_t(v);
    if (integer) return std::bit_cast<float>(uint32_t(s));
    if (scaled) return sign ? float(s) : float(v);
    if (sign) return std::max(float(s) / float((1u << (width - 1)) - 1), -1.f);
    return float(v) / float((1u << width) - 1);
  }
};
}  // namespace gfx
