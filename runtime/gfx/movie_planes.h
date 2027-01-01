// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace gfx {
// Two unassigned texture slots, in order. Keep guest addresses only
// until the next draw. The opening binds linear R8 and RG8 over NV12.
struct MoviePlanes {
  uint32_t y = 0, uv = 0;
  static constexpr uint32_t width = 1280, height = 720, bytes = width * height;

  void texture(const uint32_t* w) {
    const auto first = y;
    *this = {};
    if (w[0] != UINT32_MAX || !w[3]) return;
    const auto matches = [&](uint32_t x, uint32_t h, uint32_t format) {
      // 2D, linear aligned, pitch in groups of eight, no mip or layer.
      return w[1] == (9u | ((x / 8 - 1) << 8) | ((x - 1) << 19)) &&
             w[2] == ((h - 1) | (format << 26));
    };
    if (matches(width, height, 1)) y = w[3];
    else if (first && uint64_t(first) + bytes == w[3] && matches(width / 2, height / 2, 7)) {
      y = first;
      uv = w[3];
    }
  }
  // Limited-range BT.709, R in the low byte of the color surface.
  static uint32_t rgba(int luma, int u, int v) {
    const int a = 298 * (luma - 16);
    u -= 128; v -= 128;
    const auto channel = [](int x) { return uint32_t(std::clamp((x + 128) >> 8, 0, 255)); };
    return channel(a + 459 * v) | (channel(a - 55 * u - 136 * v) << 8) |
           (channel(a + 541 * u) << 16) | 0xff000000u;
  }
};
}  // namespace gfx
