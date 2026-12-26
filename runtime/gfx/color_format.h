// Pixel formats of color targets and simple textures. A pixel is its bytes in memory read as one little-endian number.
// The numbers are the chip's: the low 6 bits of a GX2 surface format.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace gfx::color {
using Vec = std::array<float, 4>;
enum : unsigned { R8 = 1, R16 = 5, R16F = 6, RG8 = 7, R32F = 14, RG16 = 15, RG16F = 16, R11G11B10F = 22, RGB10A2 = 25, RGBA8 = 26,
                  RG32F = 30, RGBA16 = 31, RGBA16F = 32, RGBA32F = 35 };
inline unsigned bytes(unsigned f) {
  switch (f) {
    case R8: return 1;
    case R16: case R16F: case RG8: return 2;
    case R32F: case RG16: case RG16F: case R11G11B10F: case RGB10A2: case RGBA8: return 4;
    case RG32F: case RGBA16: case RGBA16F: return 8;
    default: return 0;                          // RGBA32F does not fit in one number
  }
}
inline bool is_float(unsigned f) { return f == R16F || f == R32F || f == RG16F || f == R11G11B10F || f == RG32F || f == RGBA16F || f == RGBA32F; }
inline float to_linear(float v) { return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); }
inline float to_srgb(float v) { return v <= .0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - .055f; }

// Floats with 5 bits of exponent: half (10 bits, with a sign) and the unsigned 11 and 10 bit kinds (6 and 5 bits).
inline float widen(uint32_t v, unsigned mantissa, bool sign) {
  const uint32_t m = v & ((1u << mantissa) - 1), e = v >> mantissa & 31;
  float r = e == 31 ? (m ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity())
                    : e ? std::ldexp(float(m + (1u << mantissa)), int(e) - 15 - int(mantissa)) : std::ldexp(float(m), -14 - int(mantissa));
  return sign && (v >> (mantissa + 5) & 1) ? -r : r;
}
inline uint32_t narrow(float f, unsigned mantissa, bool sign) {
  const uint32_t minus = std::signbit(f) ? 1u << (mantissa + 5) : 0;
  if (minus && !sign) return 0;
  const float a = std::abs(f);
  if (std::isnan(a)) return 31u << mantissa | 1u << (mantissa - 1);
  int e;
  std::frexp(a, &e);                            // a is in [2^(e-1), 2^e)
  e = std::max(e, -13);
  const float scaled = std::nearbyint(std::ldexp(a, int(mantissa) + 1 - e));       // halves go to the even neighbour
  uint32_t v = a == 0 ? 0 : uint32_t(std::min(scaled, 1e6f));
  if (v) v += uint32_t(e + 13) << mantissa;     // the hidden bit adds the last one to the exponent
  return (a >= 65536.f || v >= 31u << mantissa ? 31u << mantissa : v) | minus;
}

inline uint64_t pack(unsigned f, const Vec& c) {
  auto unorm = [&](unsigned i, uint32_t most) { return uint64_t(std::clamp(c[i], 0.f, 1.f) * float(most) + .5f); };
  auto half = [&](unsigned i) { return uint64_t(narrow(c[i], 10, true)); };
  switch (f) {
    case R8: return unorm(0, 255);
    case RG8: return unorm(0, 255) | unorm(1, 255) << 8;
    case RGBA8: return unorm(0, 255) | unorm(1, 255) << 8 | unorm(2, 255) << 16 | unorm(3, 255) << 24;
    case RGB10A2: return unorm(0, 1023) | unorm(1, 1023) << 10 | unorm(2, 1023) << 20 | unorm(3, 3) << 30;
    case R16: return unorm(0, 65535);
    case RG16: return unorm(0, 65535) | unorm(1, 65535) << 16;
    case RGBA16: return unorm(0, 65535) | unorm(1, 65535) << 16 | unorm(2, 65535) << 32 | unorm(3, 65535) << 48;
    case R16F: return half(0);
    case RG16F: return half(0) | half(1) << 16;
    case RGBA16F: return half(0) | half(1) << 16 | half(2) << 32 | half(3) << 48;
    case R11G11B10F: return uint64_t(narrow(c[0], 6, false)) | uint64_t(narrow(c[1], 6, false)) << 11 | uint64_t(narrow(c[2], 5, false)) << 22;
    case R32F: return std::bit_cast<uint32_t>(c[0]);
    default: return std::bit_cast<uint32_t>(c[0]) | uint64_t(std::bit_cast<uint32_t>(c[1])) << 32;   // RG32F
  }
}
// Channels a format does not have read as 0, and alpha as 1.
inline Vec unpack(unsigned f, uint64_t v) {
  auto unorm = [&](unsigned at, uint32_t most) { return float(v >> at & most) / float(most); };
  auto half = [&](unsigned at) { return widen(uint32_t(v >> at & 65535), 10, true); };
  switch (f) {
    case R8: return {unorm(0, 255), 0, 0, 1};
    case RG8: return {unorm(0, 255), unorm(8, 255), 0, 1};
    case RGBA8: return {unorm(0, 255), unorm(8, 255), unorm(16, 255), unorm(24, 255)};
    case RGB10A2: return {unorm(0, 1023), unorm(10, 1023), unorm(20, 1023), unorm(30, 3)};
    case R16: return {unorm(0, 65535), 0, 0, 1};
    case RG16: return {unorm(0, 65535), unorm(16, 65535), 0, 1};
    case RGBA16: return {unorm(0, 65535), unorm(16, 65535), unorm(32, 65535), unorm(48, 65535)};
    case R16F: return {half(0), 0, 0, 1};
    case RG16F: return {half(0), half(16), 0, 1};
    case RGBA16F: return {half(0), half(16), half(32), half(48)};
    case R11G11B10F: return {widen(uint32_t(v) & 2047, 6, false), widen(uint32_t(v >> 11) & 2047, 6, false), widen(uint32_t(v >> 22) & 1023, 5, false), 1};
    case R32F: return {std::bit_cast<float>(uint32_t(v)), 0, 0, 1};
    default: return {std::bit_cast<float>(uint32_t(v)), std::bit_cast<float>(uint32_t(v >> 32)), 0, 1};
  }
}
// The bits that belong to the channels in mask: 1 red, 2 green, 4 blue, 8 alpha.
inline uint64_t channel_bits(unsigned f, unsigned mask) {
  static constexpr uint8_t split[][5] = {{R8, 8}, {R16, 16}, {R16F, 16}, {RG8, 8, 8}, {R32F, 32}, {RG16, 16, 16}, {RG16F, 16, 16}, {R11G11B10F, 11, 11, 10},
      {RGB10A2, 10, 10, 10, 2}, {RGBA8, 8, 8, 8, 8}, {RG32F, 32, 32}, {RGBA16, 16, 16, 16, 16}, {RGBA16F, 16, 16, 16, 16}};
  uint64_t bits = 0;
  for (const auto& s : split) if (s[0] == f)
    for (unsigned i = 0, at = 0; i < 4; at += s[1 + i++]) if (mask >> i & 1) bits |= ((uint64_t(1) << s[1 + i]) - 1) << at;
  return bits;
}
}  // namespace gfx::color
