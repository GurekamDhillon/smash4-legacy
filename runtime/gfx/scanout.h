// CPU readback for direct and explicit RGBA8 screen copies. Runs on the
// submitting thread. This component never writes to guest memory.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aperture.h"
#include "commands.h"
#include "scan.h"
#include "surface.h"
#include "../ppc/ppc.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace gfx {
class Scanout {
public:
  // Visible source pixels before screen scaling, packed as 0xRRGGBBAA.
  struct Image { uint32_t width = 0, height = 0; std::vector<uint32_t> rgba; };

  // Feed one complete sink packet at a time. An unsupported operation
  // invalidates both screens until a fresh stream starts. Never substitute
  // the last frame or CPU memory for a draw we did not execute.
  bool submit(const uint32_t* words, size_t count) {
    if (!valid_ || !words || !count || (words[0] & 0xFF000000) != MARK ||
        (words[0] & 4095) + 1 != count) return reject();
    const uint32_t op = words[0] >> 12 & 4095;
    const auto* w = words + 1;
    switch (op) {
      case CLEAR_COLOR: return (count == 6 && clear(w[0], w + 1)) || reject();
      case CLEAR_BOTH: return (count == 10 && clear(w[0], w + 2)) || reject();
      case TO_SCREEN: return (count == 10 && queue(w)) || reject();
      case SWAP:
        if (count != 1) return reject();
        front_ = std::move(pending_);
        pending_ = {};
        return true;
      case FLUSH: case DEFAULTS: case CLEAR_DEPTH: case CONTEXT: return true;
      // State alone cannot affect a full-target clear or screen copy.
      // Reject all other actions, including draws and nested display lists.
      default:
        if (op <= TESS_MAX || (op >= COLOR_BUFFER && op <= STREAM_ENABLE)) return true;
        return reject();
    }
  }

  const Image* presented(uint32_t target) const {
    if (!valid_ || (target != 1 && target != 4)) return nullptr;
    const auto& out = front_[target == 4];
    return out.rgba.empty() ? nullptr : &out;
  }

private:
  struct Source {
    uint32_t address, width, height, pitch, mode, swizzle, rows;
    bool operator==(const Source&) const = default;
    uint32_t bytes() const { return pitch * rows * 4; }
    bool overlaps(const Source& b) const {
      return uint64_t(address) < uint64_t(b.address) + b.bytes() &&
             uint64_t(b.address) < uint64_t(address) + bytes();
    }
  };
  struct Fill { Source source; uint32_t color; };
  std::array<Image, 2> pending_{}, front_{};
  std::array<Fill, 4> fills_{};  // bounded cache of full-target clears
  bool valid_ = true;
  bool reject() { valid_ = false; return false; }
  static uint32_t read(const uint8_t* p) {
    uint32_t word;
    std::memcpy(&word, p, 4);
    return ppc::swapped(word);
  }
  static bool describe(Source& s, uint32_t format) {
    if (!s.address || format != 0x1A || !s.width || s.width > 1920 || !s.height || s.height > 1080 ||
        (s.mode != 1 && s.mode != 2 && s.mode != 4 && s.mode != 16)) return false;
    const auto l = surface::level({surface::D2, s.width, s.height, 1, format, 0, s.mode, false, false}, 0);
    if (s.pitch != l.pitch || !l.size || l.size > 16 * 1024 * 1024 || l.height < s.height) return false;
    s.rows = l.height;
    return ppc::span(s.address, s.bytes(), false) != nullptr;
  }
  bool clear(uint32_t address, const uint32_t* channels) {
    const auto* d = ppc::span(address, 0x80, false);
    if (!address || !d || read(d) != surface::D2 || read(d + 12) != 1 || read(d + 24) ||
        read(d + 0x74) || read(d + 0x78) || read(d + 0x7C) != 1) return false;
    Source s{read(d + 36), read(d + 4), read(d + 8), read(d + 60), read(d + 48), read(d + 52), 0};
    if (!describe(s, read(d + 20)) || read(d + 32) < s.bytes()) return false;
    uint32_t color = 0;
    for (unsigned i = 0; i < 4; ++i) {
      const float v = std::bit_cast<float>(channels[i]);
      if (!std::isfinite(v)) return false;
      color = (color << 8) | (uint32_t)(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
    }
    Fill* slot = nullptr;
    for (auto& f : fills_) {
      if (f.source == s) { f.color = color; return true; }
      if (!f.source.address) slot = &f;
      else if (s.overlaps(f.source)) return false;
    }
    if (!slot) return false;
    *slot = {s, color};
    return true;
  }
  bool queue(const uint32_t* w) {
    const uint32_t target = w[8];
    if (target != 1 && target != 4) return false;
    uint32_t direct[9];
    if (!w[0]) {
      for (int i = 1; i < 8; ++i) if (w[i]) return false;
      if (!os::active_scan(target, direct)) return false;
      w = direct;
    }
    Source s{w[0], w[1], w[2], w[3], w[4], w[5], 0};
    if (w[6] || !describe(s, w[7])) return false;
    auto& out = pending_[target == 4];
    out.width = s.width; out.height = s.height;
    for (const auto& f : fills_) if (f.source.address && s.overlaps(f.source)) {
      if (!(s == f.source)) return false;
      out.rgba.assign(s.width * s.height, f.color);
      return true;
    }
    // Snapshot when the copy is submitted. The guest can reuse its source
    // before the next swap. Never return row or macro-tile padding as pixels.
    const aperture::Slice slice{s.pitch, s.rows, 4, s.mode == 16 ? 1u : s.mode, 0, (s.swizzle >> 8) & 7, 0, 0};
    if (!slice.valid()) return false;
    const aperture::Addressing layout(slice);
    const auto* bytes = ppc::span(s.address, s.bytes(), false);
    out.rgba.resize(s.width * s.height);
    for (uint32_t y = 0; y < s.height; ++y) for (uint32_t x = 0; x < s.width; ++x) {
      const auto offset = layout.offset(x, y);
      if (offset > s.bytes() - 4) return false;
      out.rgba[y * s.width + x] = read(bytes + offset);
    }
    return true;
  }
};
}  // namespace gfx
