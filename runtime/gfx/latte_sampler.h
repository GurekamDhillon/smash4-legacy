// One-level 2D UNORM sampling. Unsupported views never fall back to
// a constant color or an emulated render target's stale CPU bytes.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aperture.h"
#include "draw_packet.h"
#include <cmath>
#include <optional>

namespace gfx::latte {
// A color pixel as the target holds it, in one word. RGBA8 is 0xRRGGBBAA. R10G10B10A2 has red in the low bits.
inline bool color_format(unsigned format) { return format == 0x1A || format == 0x19; }
inline uint32_t pack(unsigned format, const std::array<float, 4>& c) {
  auto part = [&](unsigned i, unsigned most) { return uint32_t(std::clamp(c[i], 0.f, 1.f) * float(most) + .5f); };
  if (format == 0x19) return part(0, 1023) | part(1, 1023) << 10 | part(2, 1023) << 20 | part(3, 3) << 30;
  return part(0, 255) << 24 | part(1, 255) << 16 | part(2, 255) << 8 | part(3, 255);
}
inline std::array<float, 4> unpack(unsigned format, uint32_t v) {
  if (format == 0x19) return {float(v & 1023) / 1023.f, float(v >> 10 & 1023) / 1023.f, float(v >> 20 & 1023) / 1023.f, float(v >> 30) / 3.f};
  return {float(v >> 24) / 255.f, float(v >> 16 & 255) / 255.f, float(v >> 8 & 255) / 255.f, float(v & 255) / 255.f};
}

class Sampler {
public:
  using Pixel = std::array<float, 4>;
  // Memory whose newest contents are in the renderer. With a picture it can be sampled, if the texture is exactly that
  // surface. Without one (the target being drawn, or a depth buffer) the bytes in guest memory are old: refuse.
  struct Picture { const uint32_t* pixels; uint32_t color, base, width, height, pitch, format, mode; };
  struct Range { uint32_t address, bytes; const Picture* picture = nullptr; };
  using Targets = std::array<Range, 24>;
  bool prepare(const DrawPacket::Stage& s, unsigned image, unsigned sampler, const Targets& targets) {
    if (image >= s.textures.size() || sampler >= s.samplers.size() || !s.sampler_set[sampler]) return false;
    if (layout_) return sampler_ == sampler;
    const auto& t = s.textures[image];
    const auto& filter = s.samplers[sampler];
    width_ = 1 + (t[0] >> 19);
    height_ = 1 + (t[1] & 8191);
    unsigned mode = (t[0] >> 3) & 15;
    const unsigned format = t[1] >> 26;
    const unsigned block = surface::compressed(format) ? 4 : 1;
    const unsigned pitch = (1 + ((t[0] >> 8) & 2047)) * 8 / block;
    if ((t[0] & 7) != surface::D2 || (t[0] & 128) || (t[1] & 0x3FFE000) ||
        (t[4] & 0xF0000FFF) || t[5] || (mode != 1 && mode != 2 && mode != 4) ||
        (format != 0x1A && format != 0x19 && format != 7 && format != 1 &&
         format != 0x31 && format != 0x32 && format != 0x33 && format != 0x34 && format != 0x35)) return false;
    const auto l = surface::level({surface::D2,width_,height_,1,format,0,mode,false,false}, 0);
    if (l.pitch != pitch || l.pitch * block < width_ || l.height * block < height_ || l.mode != mode) return false;
    const uint32_t base = mode == 4 ? t[2] & ~2047u : t[2];
    const uint32_t swizzle = mode == 4 ? (t[2] >> 8) & 7 : 0;
    aperture::Slice slice{pitch,l.height,l.bits / 8,mode,0,swizzle,0,0};
    if (!base || !slice.valid() || slice.size() > 64 * 1024 * 1024 || slice.size() != l.size) return false;
    owned_ = nullptr;
    for (const auto& span : targets)
      if (span.bytes && uint64_t(base) < uint64_t(span.address) + span.bytes &&
          uint64_t(span.address) < uint64_t(base) + slice.size()) {
        const auto* p = span.picture;
        if (!p || p->base != t[2] || p->width != width_ || p->height != height_ || p->pitch != pitch ||
            p->format != format || p->mode != mode) return false;
        owned_ = p;
      }
    source_ = ppc::span(base, (uint32_t)slice.size(), false);
    if (!source_) return false;
    for (unsigned i = 0; i < 4; ++i) {
      channels_[i] = (t[4] >> (16 + 3 * i)) & 7;
      if (channels_[i] > 5) return false;
    }
    clamp_x_ = filter[0] & 7;
    clamp_y_ = (filter[0] >> 3) & 7;
    const unsigned mag = (filter[0] >> 9) & 7, min = (filter[0] >> 12) & 7;
    if ((clamp_x_ != 0 && clamp_x_ != 2) || (clamp_y_ != 0 && clamp_y_ != 2) ||
        mag != min || mag > 1 || (filter[0] & (7u << 19))) return false;
    linear_ = mag == 1;
    sampler_ = sampler;
    format_ = format;
    layout_.emplace(slice);
    return true;
  }
  bool sample(float u, float v, Pixel& result) const {
    if (!layout_ || !std::isfinite(u) || !std::isfinite(v) || std::abs(u) > 32768 || std::abs(v) > 32768)
      return false;
    const float x = u * width_ - (linear_ ? .5f : 0.f), y = v * height_ - (linear_ ? .5f : 0.f);
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    if (!texel(ix, iy, result)) return false;
    if (!linear_) return true;
    Pixel b, c, d;
    if (!texel(ix + 1, iy, b) || !texel(ix, iy + 1, c) || !texel(ix + 1, iy + 1, d)) return false;
    const float fx = x - ix, fy = y - iy;
    for (unsigned k = 0; k < 4; ++k)
      result[k] = (result[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy;
    return true;
  }
private:
  std::optional<aperture::Addressing> layout_;
  const uint8_t* source_ = nullptr;
  const Picture* owned_ = nullptr;
  std::array<unsigned, 4> channels_{};
  unsigned width_ = 0, height_ = 0, clamp_x_ = 0, clamp_y_ = 0, sampler_ = 0;
  bool linear_ = false;
  unsigned format_ = 0;
  static unsigned coord(int i, int extent, bool clamp) {
    return clamp ? std::clamp(i, 0, extent - 1) : ((i % extent) + extent) % extent;
  }
  static float bc4(const uint8_t* bytes, unsigned pixel) {
    uint64_t codes = 0;
    for (unsigned i = 0; i < 6; ++i) codes |= uint64_t(bytes[2 + i]) << (i * 8);
    const unsigned code = (codes >> (pixel * 3)) & 7;
    if (code < 2) return bytes[code] / 255.f;
    const unsigned steps = bytes[0] > bytes[1] ? 7 : 5;
    if (code > steps) return code == 7 ? 1.f : 0.f;
    return ((steps + 1 - code) * bytes[0] + (code - 1) * bytes[1]) / (steps * 255.f);
  }
  // The color half of BC2 and BC3 always has four colors. Only BC1 has the three-color form with holes.
  static void bc1(const uint8_t* bytes, unsigned pixel, float* channels, bool four = false) {
    const unsigned a = bytes[0] | (bytes[1] << 8), b = bytes[2] | (bytes[3] << 8);
    const unsigned code = (bytes[4 + pixel / 4] >> (pixel % 4 * 2)) & 3;
    if (!four && a <= b && code == 3) { std::fill_n(channels, 4, 0.f); return; }
    constexpr unsigned shifts[] = {11, 5, 0}, masks[] = {31, 63, 31};
    for (unsigned i = 0; i < 3; ++i) {
      const float lo = float((a >> shifts[i]) & masks[i]) / masks[i];
      const float hi = float((b >> shifts[i]) & masks[i]) / masks[i];
      if (code < 2) channels[i] = code ? hi : lo;
      else if (!four && a <= b) channels[i] = (lo + hi) * .5f;
      else channels[i] = code == 2 ? (lo * 2 + hi) / 3 : (lo + hi * 2) / 3;
    }
  }
  bool texel(int x, int y, Pixel& result) const {
    const auto& slice = layout_->s;
    const unsigned u = coord(x, width_, clamp_x_), v = coord(y, height_, clamp_y_);
    if (owned_) {
      const auto c = unpack(format_, owned_->pixels ? owned_->pixels[size_t(v) * width_ + u] : owned_->color);
      const float values[6] = {c[0], c[1], c[2], c[3], 0, 1};
      for (unsigned i = 0; i < 4; ++i) result[i] = values[channels_[i]];
      return true;
    }
    const unsigned scale = surface::compressed(format_) ? 4 : 1;
    const auto offset = layout_->offset(u / scale, v / scale);
    if (uint64_t(offset) + slice.bytes > slice.size()) return false;
    float values[6] = {0, 0, 0, 1, 0, 1};
    const auto* bytes = source_ + offset;
    const unsigned pixel = (u & 3) + (v & 3) * 4;
    if (format_ == 0x34 || format_ == 0x35) {
      values[0] = bc4(bytes, pixel);
      if (format_ == 0x35) values[1] = bc4(bytes + 8, pixel);
    } else if (format_ == 0x31) bc1(bytes, pixel, values);
    else if (format_ == 0x32 || format_ == 0x33) {
      bc1(bytes + 8, pixel, values, true);
      values[3] = format_ == 0x33 ? bc4(bytes, pixel) : ((bytes[pixel / 2] >> (pixel % 2 * 4)) & 15) / 15.f;
    }
    else if (format_ == 0x19) {
      uint32_t packed = 0;
      for (unsigned i = 0; i < 4; ++i) packed |= uint32_t(bytes[i]) << (i * 8);
      for (unsigned c = 0; c < 3; ++c) values[c] = ((packed >> (10 * c)) & 1023) / 1023.f;
      values[3] = (packed >> 30) / 3.f;
    } else {
      if (slice.bytes > 4) return false;
      for (unsigned c = 0; c < slice.bytes; ++c) values[c] = bytes[c] / 255.f;
    }
    for (unsigned c = 0; c < 4; ++c) result[c] = values[channels_[c]];
    return true;
  }
};
}  // namespace gfx::latte
