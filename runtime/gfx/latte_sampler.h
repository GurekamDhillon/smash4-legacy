// 2D and cube texture sampling with mipmaps. A view we do not handle is refused. It never falls back to a constant color, nor to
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
#include <cstdio>

namespace gfx { class VulkanDraw; }
namespace gfx::latte {
class Sampler {
  friend class gfx::VulkanDraw;
public:
  using Pixel = std::array<float, 4>;
  // Memory whose newest contents are in the renderer. A texture that is exactly that surface reads the pixels directly.
  // Written: the same contents are in the chip's memory too, so any other view can read them there.
  struct Picture { const uint64_t* pixels; uint32_t base, pitch, rows, format, mode; uint64_t id = 0; bool deep = false; };
  struct Range { uint32_t address, bytes; const Picture* picture = nullptr; bool written = false; };
  using Targets = std::array<Range, 32>;

  bool approximate = false;
  bool later = false;                            // do not read any bytes until fetch
  const char* fault = "unsupported texture or sampler";
  // Whether the size on the screen matters: more than one level, or two different filters.
  bool wants_lod() const { return count_ > 1 ? mips_ != 0 || mag_ != min_ : mag_ != min_; }
  unsigned width() const { return levels_[0].width; }
  unsigned height() const { return levels_[0].height; }
  bool cube() const { return faces_ == 6; }
  std::array<float, 2> shift{};                  // texels of whichever level is read, added to where it is read
  // One texel by its number, as the game sees it.
  bool load(uint32_t x, uint32_t y, uint32_t index, Pixel& out) const {
    if (index >= count_ || x >= levels_[index].width || y >= levels_[index].height) return false;
    const auto& l = levels_[index];
    face_ = 0;
    return texel(l, aperture::Addressing(l.slice), int(x), int(y), out, nullptr);
  }
  std::array<uint32_t, 4> size(uint32_t index) const {
    index = std::min(index, count_ - 1);
    return {levels_[index].width, levels_[index].height, 1, count_};
  }
  static bool is_cube(const std::array<uint32_t, 7>& t) { return (t[0] & 7) == surface::CUBE; }

  bool prepare(const DrawPacket::Stage& s, unsigned image, unsigned sampler, const Targets& targets, const GpuMemory* memory = nullptr) {
    if (image >= s.textures.size() || sampler >= s.samplers.size() || !s.sampler_set[sampler]) return refuse("sampler never set");
    if (count_) return sampler_ == sampler || refuse("one texture with two samplers");
    const auto& t = s.textures[image];
    const auto& filter = s.samplers[sampler];
    format_ = t[1] >> 26;
    const bool compressed = surface::compressed(format_), deep = t[0] & 128;
    const unsigned block = compressed ? 4 : 1, width = 1 + (t[0] >> 19), height = 1 + (t[1] & 8191), mode = t[0] >> 3 & 15;
    const unsigned pitch = (1 + (t[0] >> 8 & 2047)) * 8 / block;
    if (((t[0] & 7) != surface::D2 && !is_cube(t)) || (t[1] & 0x3FFE000)) return refuse(kind_of(t[0] & 7));
    faces_ = is_cube(t) ? 6 : 1;
    const unsigned kind = t[4] >> 8 & 3, signs = t[4] & 255;
    if (kind != (color::is_float(format_) || format_ == color::D32FS8 ? 2u : 0u) && !(kind == 2 && format_ == color::D24S8)) return refuse("integer texture");
    packed_ = kind == 2 && format_ == color::D24S8;
    // A float says itself whether it has a sign.
    sign_ = signs && !color::is_float(format_) && format_ != color::D24S8 && format_ != color::D32FS8;
    if (sign_ && (signs != 0x55 || !(color::can_sign(format_) || format_ == 0x34 || format_ == 0x35))) return refuse("signed texture of this format");
    if (t[4] >> 12 & 3) return refuse("texture byte order");
    if (t[5] >> 4 & 0x1FFF || (t[5] >> 17 & 0x1FFF) > (cube() ? 5u : 0u)) return refuse("texture array");
    if (!compressed && !color::bytes(format_) && !color::only_read(format_)) return refuse(unsupported_format(format_));
    srgb_ = t[4] >> 11 & 1;
    if (srgb_ && format_ != color::RGBA8 && (format_ < 0x31 || format_ > 0x33)) return refuse("sRGB for this format");
    if (deep && format_ != color::R16 && format_ != color::R32F && format_ != color::D24S8 && format_ != color::D32FS8) return refuse("depth layout for this format");
    const unsigned first = t[4] >> 28, last = std::max(t[5] & 15, first);
    if (last > 13) return refuse("too many mipmaps");
    const surface::Shape shape{cube() ? surface::CUBE : surface::D2, width, height, faces_, format_, 0, mode, deep, false};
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
      if (!base || !to.slice.valid() || to.slice.size() * faces_ > 64 * 1024 * 1024 || (cube() && to.slice.thickness() != 1)) return refuse("texture layout");
      const uint32_t size = (uint32_t)to.slice.size() * faces_;
      to.owned = nullptr; to.id = 0; to.bytes = nullptr; to.at = base;
      for (const auto& span : targets) {
        if (!span.bytes || uint64_t(base) >= uint64_t(span.address) + span.bytes || uint64_t(span.address) >= uint64_t(base) + size) continue;
        const auto* p = span.picture;
        if (p && !mip && !cube() && p->base == given && p->pitch == l.pitch && p->rows == l.height && p->format == format_ && p->mode == l.mode && p->deep == deep)
          { to.owned = p->pixels; to.id = p->id; }
        else if (!span.written) return refuse("texture overlaps a target being drawn");
      }
      if (!to.id && !to.owned && !later && !(to.bytes = chip_bytes(memory, base, size, to.copy))) return refuse("texture bytes not available");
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
  // The bytes of one level, after prepare with `later`.
  bool fetch(unsigned index, const GpuMemory* memory) {
    auto& l = levels_[index];
    if (!l.bytes && !(l.bytes = chip_bytes(memory, l.at, uint32_t(l.slice.size()) * faces_, l.copy))) return refuse("texture bytes not available");
    return true;
  }
  // One texel before the channels are put in the order the game asks for, and before sRGB.
  bool raw(unsigned index, unsigned face, unsigned x, unsigned y, Pixel& out) const {
    auto slice = levels_[index].slice;
    slice.layer = face; face_ = face;
    float values[6];
    if (!stored(levels_[index], aperture::Addressing(slice), int(x), int(y), values)) return false;
    std::copy_n(values, 4, out.begin());
    return true;
  }
  // lod: 0 when one texel of the first level covers one pixel. reference: depth to compare with, or null.
  // Cube: u and v go from 1 to 2 across a face, the way shaders make them from the CUBE instruction.
  bool sample(float u, float v, float lod, Pixel& result, const float* reference = nullptr, float side = 0) const {
    if (cube()) {
      if (!(side >= 0 && side < 5.5f) || !std::isfinite(u) || !std::isfinite(v)) return false;
      face_ = unsigned(side + .5f); u -= 1; v -= 1;
    } else face_ = 0;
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
    uint32_t at = 0;                             // guest address
    const uint64_t* owned = nullptr;            // the renderer's pixels for exactly this surface
    uint64_t id = 0;                             // and the surface's number
    std::vector<uint8_t> copy;
  };
  std::array<Level, 14> levels_;
  std::array<unsigned, 4> channels_{};
  unsigned faces_ = 1;
  mutable unsigned face_ = 0;
  unsigned count_ = 0, format_ = 0, sampler_ = 0, wrap_x_ = 0, wrap_y_ = 0, border_ = 0, mag_ = 0, min_ = 0, mips_ = 0, compare_ = 0, ratio_ = 0;
  float lowest_ = 0, highest_ = 0, bias_ = 0;
  bool srgb_ = false, sign_ = false, packed_ = false;
  bool refuse(const char* why) { fault = why; return false; }
  static const char* kind_of(uint32_t dim) {
    static constexpr const char* names[] = {"a texture with one dimension", "a flat texture with several slices", "a texture with three dimensions", "a cube with several cubes",
                                            "a texture with one dimension and slices", "a flat texture with slices", "a texture with several samples", "a texture with several samples and slices"};
    return names[dim & 7];
  }
  // Names the format, so a report says what to write next. The text outlives every sampler.
  static const char* unsupported_format(unsigned format) {
    static const auto names = [] {
      std::array<std::array<char, 40>, 64> t{};
      for (unsigned i = 0; i < 64; ++i) std::snprintf(t[i].data(), t[i].size(), "unsupported texture format %u", i);
      return t;
    }();
    return names[format & 63].data();
  }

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
    const float x = u * float(l.width) - (linear ? .5f : 0.f) + shift[0], y = v * float(l.height) - (linear ? .5f : 0.f) + shift[1];
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    if (cube()) return around(l, linear, x, y, ix, iy, result, reference);
    if (!texel(l, layout, ix, iy, result, reference)) return false;
    if (!linear) return true;
    Pixel b, c, d;
    if (!texel(l, layout, ix + 1, iy, b, reference) || !texel(l, layout, ix, iy + 1, c, reference) || !texel(l, layout, ix + 1, iy + 1, d, reference)) return false;
    const float fx = x - float(ix), fy = y - float(iy);
    for (unsigned k = 0; k < 4; ++k)
      result[k] = (result[k] * (1 - fx) + b[k] * fx) * (1 - fy) + (c[k] * (1 - fx) + d[k] * fx) * fy;
    return true;
  }
  // Filtering goes on across the edges of a cube. At its corners only three texels meet: their average stands in for the fourth.
  bool around(const Level& l, bool linear, float x, float y, int ix, int iy, Pixel& result, const float* reference) const {
    const int last = int(l.width) - 1;
    if (!linear) return on_face(l, face_, std::clamp(ix, 0, last), std::clamp(iy, 0, last), result, reference);
    Pixel four[4];
    int hole = -1;
    for (int k = 0; k < 4; ++k) {
      int i = std::clamp(ix, -1, last) + (k & 1), j = std::clamp(iy, -1, last) + (k >> 1);
      unsigned face = face_;
      const bool out_x = i < 0 || i > last, out_y = j < 0 || j > last;
      if (out_x && out_y) { hole = k; continue; }
      if (out_x || out_y) {
        // The middle of the missing texel, a little past the edge, seen from the center of the cube
        std::array<float, 3> d;
        direction(face, (float(i) + .5f) / float(l.width), (float(j) + .5f) / float(l.width), d);
        float s, t, major;
        project(d[0], d[1], d[2], s, t, major, face);
        auto cell = [&](float v) { return std::clamp(int(std::floor((v / std::abs(major) + .5f) * float(l.width))), 0, last); };
        i = cell(s); j = cell(t);
      }
      if (!on_face(l, face, i, j, four[k], reference)) return false;
    }
    if (hole >= 0) for (unsigned c = 0; c < 4; ++c) {
      float sum = 0;
      for (int k = 0; k < 4; ++k) if (k != hole) sum += four[k][c];
      four[hole][c] = sum / 3;
    }
    const float fx = x - float(ix), fy = y - float(iy);
    for (unsigned k = 0; k < 4; ++k) result[k] = (four[0][k] * (1 - fx) + four[1][k] * fx) * (1 - fy) + (four[2][k] * (1 - fx) + four[3][k] * fx) * fy;
    return true;
  }
  bool on_face(const Level& l, unsigned face, int i, int j, Pixel& result, const float* reference) const {
    auto slice = l.slice;
    slice.layer = face;
    face_ = face;
    return texel(l, aperture::Addressing(slice), i, j, result, reference);
  }
public:
  // What the CUBE instruction works out: which face a direction hits, where, and twice the longest part.
  static void project(float x, float y, float z, float& s, float& t, float& major, unsigned& face) {
    const float ax = std::abs(x), ay = std::abs(y), az = std::abs(z);
    if (az >= ax && az >= ay) { t = -y; s = z < 0 ? -x : x; major = 2 * z; face = z < 0 ? 5 : 4; }
    else if (ay >= ax) { t = y < 0 ? -z : z; s = x; major = 2 * y; face = y < 0 ? 3 : 2; }
    else { t = -y; s = x < 0 ? z : -z; major = 2 * x; face = x < 0 ? 1 : 0; }
  }
  // The other way: from a place on a face, 0 to 1 across, to a direction.
  static void direction(unsigned face, float u, float v, std::array<float, 3>& d) {
    const float a = 2 * u - 1, b = 2 * v - 1, m = face & 1 ? -1.f : 1.f;
    if (face < 2) d = {m, -b, -m * a};
    else if (face < 4) d = {a, m, m * b};
    else d = {m * a, -b, m};
  }
private:
  static float bc4(const uint8_t* bytes, unsigned pixel, bool sign = false) {
    if (sign) {
      auto end = [&](unsigned i) { return std::max(float(int8_t(bytes[i])) / 127.f, -1.f); };
      uint64_t codes = 0;
      for (unsigned i = 0; i < 6; ++i) codes |= uint64_t(bytes[2 + i]) << (i * 8);
      const unsigned code = codes >> (pixel * 3) & 7;
      if (code < 2) return end(code);
      const unsigned steps = int8_t(bytes[0]) > int8_t(bytes[1]) ? 7 : 5;
      if (code > steps) return code == 7 ? 1.f : -1.f;
      return (float(steps + 1 - code) * end(0) + float(code - 1) * end(1)) / float(steps);
    }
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
  // The texel's channels, then 0 and 1, which the game can ask for too.
  bool stored(const Level& l, const aperture::Addressing& layout, int u, int v, float (&values)[6]) const {
    constexpr float empty[] = {0, 0, 0, 1, 0, 1};
    std::copy_n(empty, 6, values);
    if (l.owned) {
      const auto c = color::unpack(format_, l.owned[size_t(v) * l.slice.pitch + unsigned(u)], sign_);
      std::copy_n(c.begin(), 4, values);
    } else {
      const unsigned scale = surface::compressed(format_) ? 4 : 1;
      const auto offset = layout.offset(unsigned(u) / scale, unsigned(v) / scale);
      if (uint64_t(offset) + l.slice.bytes > l.slice.size()) return false;
      const auto* bytes = l.bytes + face_ * l.slice.size() + offset;
      const unsigned pixel = (unsigned(u) & 3) + (unsigned(v) & 3) * 4;
      if (format_ == 0x34 || format_ == 0x35) {
        values[0] = bc4(bytes, pixel, sign_);
        if (format_ == 0x35) values[1] = bc4(bytes + 8, pixel, sign_);
      } else if (format_ == 0x31) bc1(bytes, pixel, values);
      else if (format_ == 0x32 || format_ == 0x33) {
        bc1(bytes + 8, pixel, values, true);
        values[3] = format_ == 0x33 ? bc4(bytes, pixel) : ((bytes[pixel / 2] >> (pixel % 2 * 4)) & 15) / 15.f;
      } else if (color::only_read(format_)) {
        const auto c = color::unpack_read(format_, bytes, packed_);
        std::copy_n(c.begin(), 4, values);
      } else {
        uint64_t raw = 0;
        for (unsigned i = 0; i < l.slice.bytes; ++i) raw |= uint64_t(bytes[i]) << (8 * i);
        const auto c = color::unpack(format_, raw, sign_);
        std::copy_n(c.begin(), 4, values);
      }
    }
    return true;
  }
  bool texel(const Level& l, const aperture::Addressing& layout, int x, int y, Pixel& result, const float* reference) const {
    const int u = coordinate(x, int(l.width), wrap_x_), v = coordinate(y, int(l.height), wrap_y_);
    float values[6];
    if (u < 0 || v < 0) {
      std::fill_n(values, 3, border_ == 2 ? 1.f : 0.f);
      values[3] = border_ ? 1.f : 0.f;
      if (!reference) { std::copy_n(values, 4, result.begin()); return true; }
    } else if (!stored(l, layout, u, v, values)) return false;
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
