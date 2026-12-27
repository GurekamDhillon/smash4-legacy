// 2D texture sampling with mipmaps. A view we do not handle is refused. It never falls back to a constant color, nor to
// guest bytes that the chip has drawn over since.
//
// Anisotropic filters are sampled as ordinary ones, and `approximate` says so.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aperture.h"
#include "color_format.h"
#include "draw_packet.h"
#include "gpu_memory.h"
#include <cmath>

namespace gfx { class VulkanDraw; }
namespace gfx::latte {
class Sampler {
  friend class gfx::VulkanDraw;
public:
  using Pixel = std::array<float, 4>;
  // Memory whose newest contents are in the renderer. A texture that is exactly that surface reads the pixels directly.
  // Written: the same contents are in the chip's memory too, so any other view can read them there.
  struct Picture { const uint64_t* pixels; uint32_t base, pitch, rows, format, mode; uint64_t id = 0; };
  struct Range { uint32_t address, bytes; const Picture* picture = nullptr; bool written = false; };
  using Targets = std::array<Range, 32>;

  bool approximate = false;
  const char* fault = "unsupported texture or sampler";
  // Whether the size on the screen matters: more than one level, or two different filters.
  bool wants_lod() const { return count_ > 1 ? mips_ != 0 || mag_ != min_ : mag_ != min_; }
  unsigned width() const { return levels_[0].width; }
  unsigned height() const { return levels_[0].height; }

  bool prepare(const DrawPacket::Stage& s, unsigned image, unsigned sampler, const Targets& targets, const GpuMemory* memory = nullptr, bool preview = false) {
    if (image >= s.textures.size() || sampler >= s.samplers.size() || !s.sampler_set[sampler]) return refuse("sampler never set");
    if (count_) return sampler_ == sampler || refuse("one texture with two samplers");
    const auto& t = s.textures[image];
    const auto& filter = s.samplers[sampler];
    format_ = t[1] >> 26;
    const bool compressed = surface::compressed(format_), deep = t[0] & 128;
    const unsigned block = compressed ? 4 : 1, width = 1 + (t[0] >> 19), height = 1 + (t[1] & 8191), mode = t[0] >> 3 & 15;
    const unsigned pitch = (1 + (t[0] >> 8 & 2047)) * 8 / block;
    if ((t[0] & 7) != surface::D2 || (t[1] & 0x3FFE000)) return refuse("texture that is not plain 2D");
    const bool approx = preview && (t[4] & 255) == 0x55 && (format_ == color::RGBA8 || format_ == color::RGB10A2);
    if ((t[4] & 255) && !approx) return refuse("signed texture");
    if ((t[4] >> 8 & 3) != (color::is_float(format_) ? 2u : 0u)) return refuse("integer texture");
    if (t[4] >> 12 & 3) return refuse("texture byte order");
    if (t[5] >> 4) return refuse("texture array");
    if (!compressed && !color::bytes(format_)) return refuse("unsupported texture format");
    srgb_ = t[4] >> 11 & 1;
    if (srgb_ && format_ != color::RGBA8 && (format_ < 0x31 || format_ > 0x33)) return refuse("sRGB for this format");
    if (deep && format_ != color::R16 && format_ != color::R32F) return refuse("depth layout for this format");
    const unsigned first = t[4] >> 28, last = std::max(t[5] & 15, first);
    if (last > 13) return refuse("too many mipmaps");
    const surface::Shape shape{surface::D2, width, height, 1, format_, 0, mode, deep, false};
    const auto top = surface::level(shape, 0);
    if (top.pitch != pitch || top.pitch * block < width || top.height * block < height || top.mode != mode) return refuse("texture layout");
    // GX2 mixes bank and pipe bits into the address of a macro-tiled image. See texture() in os/gx2.cpp.
    const bool macro = last && surface::macro_tiled(surface::level(shape, 1).mode);
    const auto all = last ? surface::layout(shape, last + 1, 0, macro ? t[3] & 0x700 : 0) : surface::Layout{};
    for (unsigned mip = first; mip <= last; ++mip) {
      auto& to = levels_[mip - first];
      const auto l = mip ? surface::level(shape, mip) : top;
      const bool tiled = surface::macro_tiled(l.mode);
      const uint32_t given = mip ? t[3] : t[2], origin = mip ? (macro ? given & ~2047u : given) : (tiled ? given & ~2047u : given);
      const uint32_t base = origin + (mip > 1 ? all.offsets[mip - 1] : 0);
      to.width = std::max(width >> mip, 1u); to.height = std::max(height >> mip, 1u);
      to.slice = {l.pitch, l.height, l.bits / 8, l.mode, 0, tiled ? given >> 8 & 7 : 0, deep ? 1u : 0u, 0};
      if (!base || !to.slice.valid() || to.slice.size() > 64 * 1024 * 1024) return refuse("texture layout");
      const uint32_t size = (uint32_t)to.slice.size();
      to.owned = nullptr; to.id = 0;
      for (const auto& span : targets) {
        if (!span.bytes || uint64_t(base) >= uint64_t(span.address) + span.bytes || uint64_t(span.address) >= uint64_t(base) + size) continue;
        const auto* p = span.picture;
        if (p && !mip && p->base == given && p->pitch == l.pitch && p->rows == l.height && p->format == format_ && p->mode == l.mode && !deep)
          { to.owned = p->pixels; to.id = p->id; }
        else if (!span.written) return refuse("texture overlaps a target being drawn");
      }
      if (!to.owned && !(to.bytes = chip_bytes(memory, base, size, to.copy))) return refuse("texture bytes not available");
    }
    for (unsigned i = 0; i < 4; ++i) {
      channels_[i] = t[4] >> (16 + 3 * i) & 7;
      if (channels_[i] > 5) return refuse("texture channel choice");
    }
    wrap_x_ = filter[0] & 7; wrap_y_ = filter[0] >> 3 & 7;
    border_ = filter[0] >> 22 & 3;
    for (unsigned w : {wrap_x_, wrap_y_}) if (w == 4 || w == 5 || w == 7 || (w == 6 && border_ == 3)) return refuse("texture edge mode");
    const unsigned mag = filter[0] >> 9 & 7, min = filter[0] >> 12 & 7;
    if ((mag & 3) > 1 || (min & 3) > 1) return refuse("bicubic filter");
    mag_ = mag & 3; min_ = min & 3;
    approximate = (mag | min) & 4 || filter[0] >> 19 & 7;
    ratio_ = filter[0] >> 19 & 7;
    mips_ = filter[0] >> 17 & 3;
    if (mips_ == 3) return refuse("mipmap filter");
    compare_ = filter[0] >> 26 & 7;
    lowest_ = float(filter[1] & 1023) / 64; highest_ = float(filter[1] >> 10 & 1023) / 64;
    bias_ = float(int32_t(filter[1]) >> 20) / 64;
    sampler_ = sampler;
    count_ = last - first + 1;
    return true;
  }
  // lod: 0 when one texel of the first level covers one pixel. reference: depth to compare with, or null.
  bool sample(float u, float v, float lod, Pixel& result, const float* reference = nullptr) const {
    if (!count_ || !std::isfinite(u) || !std::isfinite(v) || std::abs(u) > 32768 || std::abs(v) > 32768) return false;
    lod = std::clamp(lod + bias_, lowest_, std::max(lowest_, highest_));
    const bool linear = lod <= 0 ? mag_ : min_;
    const float most = float(count_ - 1), at = mips_ ? std::clamp(lod, 0.f, most) : 0.f;
    if (mips_ != 2) return level(unsigned(at + .5f), linear, u, v, result, reference);
    const unsigned lower = unsigned(at);
    if (!level(lower, linear, u, v, result, reference)) return false;
    const float part = at - float(lower);
    if (part == 0) return true;
    Pixel next;
    if (!level(lower + 1, linear, u, v, next, reference)) return false;
    for (unsigned k = 0; k < 4; ++k) result[k] += (next[k] - result[k]) * part;
    return true;
  }

private:
  struct Level {
    unsigned width = 0, height = 0;
    aperture::Slice slice{};
    const uint8_t* bytes = nullptr;
    const uint64_t* owned = nullptr;            // the renderer's pixels for exactly this surface
    uint64_t id = 0;                             // and the surface's number
    std::vector<uint8_t> copy;
  };
  std::array<Level, 14> levels_;
  std::array<unsigned, 4> channels_{};
  unsigned count_ = 0, format_ = 0, sampler_ = 0, wrap_x_ = 0, wrap_y_ = 0, border_ = 0, mag_ = 0, min_ = 0, mips_ = 0, compare_ = 0, ratio_ = 0;
  float lowest_ = 0, highest_ = 0, bias_ = 0;
  bool srgb_ = false;
  bool refuse(const char* why) { fault = why; return false; }

  // Which texel, or -1 for the border.
  static int coordinate(int i, int extent, unsigned mode) {
    switch (mode) {
      case 0: return ((i % extent) + extent) % extent;
      case 1: { const int j = ((i % (2 * extent)) + 2 * extent) % (2 * extent); return j < extent ? j : 2 * extent - 1 - j; }
      case 3: return std::min(i < 0 ? -1 - i : i, extent - 1);
      case 6: return i < 0 || i >= extent ? -1 : i;
      default: return std::clamp(i, 0, extent - 1);
    }
  }
  bool level(unsigned index, bool linear, float u, float v, Pixel& result, const float* reference) const {
    const auto& l = levels_[index];
    const aperture::Addressing layout(l.slice);
    const float x = u * float(l.width) - (linear ? .5f : 0.f), y = v * float(l.height) - (linear ? .5f : 0.f);
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    if (!texel(l, layout, ix, iy, result, reference)) return false;
    if (!linear) return true;
    Pixel b, c, d;
    if (!texel(l, layout, ix + 1, iy, b, reference) || !texel(l, layout, ix, iy + 1, c, reference) || !texel(l, layout, ix + 1, iy + 1, d, reference)) return false;
    const float fx = x - float(ix), fy = y - float(iy);
    for (unsigned k = 0; k < 4; ++k)
      result[k] = (result[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy;
    return true;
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
  template <typename T> static bool holds(unsigned how, T a, T b) {
    switch (how) {
      case 0: return false;
      case 1: return a < b;
      case 2: return a == b;
      case 3: return a <= b;
      case 4: return a > b;
      case 5: return a != b;
      case 6: return a >= b;
      default: return true;
    }
  }
  bool texel(const Level& l, const aperture::Addressing& layout, int x, int y, Pixel& result, const float* reference) const {
    const int u = coordinate(x, int(l.width), wrap_x_), v = coordinate(y, int(l.height), wrap_y_);
    float values[6] = {0, 0, 0, 1, 0, 1};
    if (u < 0 || v < 0) {
      std::fill_n(values, 3, border_ == 2 ? 1.f : 0.f);
      values[3] = border_ ? 1.f : 0.f;
      if (!reference) { std::copy_n(values, 4, result.begin()); return true; }
    } else if (l.owned) {
      const auto c = color::unpack(format_, l.owned[size_t(v) * l.slice.pitch + unsigned(u)]);
      std::copy_n(c.begin(), 4, values);
    } else {
      const unsigned scale = surface::compressed(format_) ? 4 : 1;
      const auto offset = layout.offset(unsigned(u) / scale, unsigned(v) / scale);
      if (uint64_t(offset) + l.slice.bytes > l.slice.size()) return false;
      const auto* bytes = l.bytes + offset;
      const unsigned pixel = (unsigned(u) & 3) + (unsigned(v) & 3) * 4;
      if (format_ == 0x34 || format_ == 0x35) {
        values[0] = bc4(bytes, pixel);
        if (format_ == 0x35) values[1] = bc4(bytes + 8, pixel);
      } else if (format_ == 0x31) bc1(bytes, pixel, values);
      else if (format_ == 0x32 || format_ == 0x33) {
        bc1(bytes + 8, pixel, values, true);
        values[3] = format_ == 0x33 ? bc4(bytes, pixel) : ((bytes[pixel / 2] >> (pixel % 2 * 4)) & 15) / 15.f;
      } else {
        uint64_t raw = 0;
        for (unsigned i = 0; i < l.slice.bytes; ++i) raw |= uint64_t(bytes[i]) << (8 * i);
        const auto c = color::unpack(format_, raw);
        std::copy_n(c.begin(), 4, values);
      }
    }
    if (srgb_) for (unsigned i = 0; i < 3; ++i) values[i] = color::to_linear(values[i]);
    if (reference) { result = {holds(compare_, *reference, values[0]) ? 1.f : 0.f, 0, 0, 1}; return true; }
    for (unsigned c = 0; c < 4; ++c) {
      result[c] = values[channels_[c]];
      if (!std::isfinite(result[c])) return false;
    }
    return true;
  }
};
}  // namespace gfx::latte
