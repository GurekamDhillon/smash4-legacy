// CPU rendering and readback for direct and explicit RGBA8 screen copies. Runs on the
// submitting thread. This component never writes to guest memory.
//
// Color targets (RGBA8 and R10G10B10A2) and depth targets live here after a clear, a draw or a copy. A later draw can
// use a finished color target as a texture. The guest's own bytes for them are old from then on and are never read.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aperture.h"
#include "commands.h"
#include "latte_raster.h"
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
      case CLEAR_BOTH: return (count == 10 && clear(w[0], w + 2) && clear_depth(w[1], w[6], w[7], w[8])) || reject();
      case CLEAR_DEPTH: return (count == 5 && clear_depth(w[0], w[1], w[2], w[3])) || reject();
      case COPY_SURFACE: return (count == 7 && copy(w)) || reject();
      case TO_SCREEN: return (count == 10 && queue(w)) || reject();
      case SWAP:
        if (count != 1) return reject();
        front_ = std::move(pending_);
        pending_ = {};
        return true;
      case INVALIDATE:
        if (count != 4) return reject();
        // A subsequent read will observe fresh guest bytes directly. A
        // write overlapping a target we own would require synchronization.
        // Flushing the chip's own color or depth caches (bits 4 and 5, without the CPU's bit 6) changes nothing:
        // games do it between drawing a picture and using it as a texture.
        if ((w[0] & 0x30) && !(w[0] & 0x40)) return true;
        for (const auto& f : fills_)
          if (f.source.address && touches(w[1], w[2], f.source.address, f.source.bytes())) return reject();
        for (auto& d : depths_) if (d.address && touches(w[1], w[2], d.address, d.bytes)) d = {};
        return true;
      case FLUSH: case DEFAULTS: case CONTEXT: return true;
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

  // The bridge supplies the complete state after expanding display lists.
  // Only a known clear establishes a renderer-owned target. An unsupported
  // operation invalidates all output, including any partial raster writes.
  bool draw(const DrawPacket& packet) {
    if (!valid_) return false;
    const auto& targets = packet.bindings.color;
    const auto& target = targets[0];
    if (packet.draw.issue != DrawIssue::ShaderExecution) return block(explain(packet.draw.issue));
    for (size_t i = 1; i < targets.size(); ++i)
      if (targets[i].address) return block("multiple color attachments");
    const unsigned format = (target.info >> 2) & 63;
    if (!target.address || target.view || !latte::color_format(format) ||
        (target.info & ((15u << 12) | (3u << 16) | (3u << 18)))) return block("unsupported color target");
    for (auto& f : fills_) {
      const auto& s = f.source;
      if (!s.address) continue;
      if (s.base() != target.address) continue;
      const unsigned pitch = ((target.size & 1023) + 1) * 8;
      const unsigned tiles = ((target.size >> 10) & 0xFFFFF) + 1;
      const unsigned mode = (target.info >> 8) & 15;
      if (pitch != s.pitch || tiles * 64 != s.pitch * s.rows || mode != (s.mode & 15) || format != s.format)
        return block("draw target differs from the clear");
      if (f.pixels.empty()) f.pixels.assign(s.width * s.height, f.color);
      latte::Raster raster(packet);
      latte::Sampler::Targets ranges{};
      std::array<latte::Sampler::Picture, colors> pictures;
      static_assert(colors + depths <= std::tuple_size_v<latte::Sampler::Targets>);
      for (size_t i = 0; i < fills_.size(); ++i) {
        const auto& t = fills_[i].source;
        if (!t.address) continue;
        pictures[i] = {fills_[i].pixels.empty() ? nullptr : fills_[i].pixels.data(), fills_[i].color, t.base(),
                       t.width, t.height, t.pitch, t.format, t.mode & 15};
        ranges[i] = {t.address, t.bytes(), &fills_[i] == &f ? nullptr : &pictures[i]};
      }
      for (size_t i = 0; i < depths_.size(); ++i) if (depths_[i].address) ranges[colors + i] = {depths_[i].address, depths_[i].bytes};
      latte::DepthTarget* depth = nullptr;
      if (packet.bindings.depth_control & 3) {
        const auto& d = packet.bindings.depth;
        for (auto& known : depths_)
          if (known.address && known.address == d.address && known.size == d.size && !d.view &&
              known.pixels.kind == (d.info & 7) && known.mode == (d.info >> 15 & 15)) depth = &known.pixels;
        if (!depth) return block("depth target has no matching clear");
      }
      if (!raster.submit(f.pixels, s.width, s.height, ranges, depth, format)) return block(raster.fault);
      fragments_ += raster.fragments;
      return true;
    }
    return block("draw target has no matching clear");
  }
  const char* render_error() const { return error_; }
  uint64_t fragments() const { return fragments_; }

private:
  struct Source {
    uint32_t address, width, height, pitch, mode, swizzle, rows, format;
    bool operator==(const Source&) const = default;
    uint32_t bytes() const { return pitch * rows * 4; }
    // The address the chip is given, with the bank and pipe bits mixed in.
    uint32_t base() const { return address ^ (surface::macro_tiled(mode) && (swizzle & 0xFF0000) ? swizzle & 65535 : 0); }
    bool overlaps(const Source& b) const {
      return uint64_t(address) < uint64_t(b.address) + b.bytes() &&
             uint64_t(b.address) < uint64_t(address) + bytes();
    }
  };
  struct Fill { Source source; uint32_t color; std::vector<uint32_t> pixels; };
  std::array<Image, 2> pending_{}, front_{};
  struct Depth { uint32_t address, bytes, size, mode; latte::DepthTarget pixels; };
  static constexpr size_t colors = 16, depths = 8;
  std::array<Fill, colors> fills_{};  // bounded cache of targets with known contents
  std::array<Depth, depths> depths_{};
  bool valid_ = true;
  const char* error_ = nullptr;
  uint64_t fragments_ = 0;
  bool block(const char* reason) { error_ = reason; return reject(); }
  bool reject() { valid_ = false; return false; }
  static uint32_t read(const uint8_t* p) {
    uint32_t word;
    std::memcpy(&word, p, 4);
    return ppc::swapped(word);
  }
  static bool touches(uint32_t at, uint32_t bytes, uint32_t address, uint32_t size) {
    return !at || !bytes || (uint64_t(at) < uint64_t(address) + size && uint64_t(address) < uint64_t(at) + bytes);
  }
  static bool describe(Source& s, uint32_t format) {
    s.format = format;
    if (!s.address || !latte::color_format(format) || !s.width || s.width > 1920 || !s.height || s.height > 1080 ||
        (s.mode != 1 && s.mode != 2 && s.mode != 4 && s.mode != 16)) return false;
    const auto l = surface::level({surface::D2, s.width, s.height, 1, format, 0, s.mode, false, false}, 0);
    if (s.pitch != l.pitch || !l.size || l.size > 16 * 1024 * 1024 || l.height < s.height) return false;
    s.rows = l.height;
    return ppc::span(s.address, s.bytes(), false) != nullptr;
  }
  // GX2Surface, the first part of a color, depth or texture structure.
  static const uint8_t* flat(uint32_t address, uint32_t bytes) {
    const auto* d = address ? ppc::span(address, bytes, false) : nullptr;
    return d && read(d) == surface::D2 && read(d + 12) == 1 && !read(d + 24) ? d : nullptr;
  }
  static bool describe(Source& s, const uint8_t* d) {
    s = {read(d + 36), read(d + 4), read(d + 8), read(d + 60), read(d + 48), read(d + 52), 0, 0};
    return describe(s, read(d + 20)) && read(d + 32) >= s.bytes();
  }
  // The place for this surface's new contents. Partly covering another target is refused: its rest would be lost.
  Fill* place(const Source& s) {
    Fill* slot = nullptr;
    for (auto& f : fills_) {
      if (f.source == s) return &f;
      if (!f.source.address) slot = &f;
      else if (s.overlaps(f.source)) return nullptr;
    }
    if (slot) for (auto& d : depths_) if (d.address && touches(s.address, s.bytes(), d.address, d.bytes)) d = {};
    return slot;
  }
  bool clear(uint32_t address, const uint32_t* channels) {
    const auto* d = flat(address, 0x80);
    Source s;
    if (!d || read(d + 0x74) || read(d + 0x78) || read(d + 0x7C) != 1 || !describe(s, d)) return false;
    latte::Vec color;
    for (unsigned i = 0; i < 4; ++i) {
      color[i] = std::bit_cast<float>(channels[i]);
      if (!std::isfinite(color[i])) return false;
    }
    Fill* f = place(s);
    if (!f) return false;
    f->source = s; f->color = latte::pack(s.format, color); f->pixels.clear();
    return true;
  }
  // A depth buffer we cannot describe is only forgotten: a later draw that tests against it is refused by name.
  bool clear_depth(uint32_t address, uint32_t value, uint32_t stencil, uint32_t which) {
    const auto* d = flat(address, 0x80);
    if (!d) return true;
    const uint32_t format = read(d + 20), image = read(d + 36);
    const uint32_t kind = format == 5 ? 1 : format == 0x11 ? 3 : format == 0x80E ? 6 : format == 0x81C ? 7 : 0;
    const surface::Shape shape{surface::D2, read(d + 4), read(d + 8), 1, format, 0, read(d + 48), false, false};
    Depth* slot = nullptr;
    for (auto& k : depths_) if (k.address == image && image) slot = &k;
    const bool plain = kind && image && !read(d + 0x74) && !read(d + 0x78) && read(d + 0x7C) == 1 && shape.width &&
                       shape.width <= 1920 && shape.height && shape.height <= 1080 && shape.mode && shape.mode < 16;
    const auto l = plain ? surface::level(shape, 0) : surface::Level{};
    const float z = std::bit_cast<float>(value);
    if (!plain || !l.size || l.size > 32 * 1024 * 1024 || !std::isfinite(z) || (image & 255)) {
      if (slot) *slot = {};
      return true;
    }
    const uint32_t bytes = (uint32_t)l.size, size = (l.pitch / 8 - 1) | (l.pitch * l.height / 64 - 1) << 10;
    for (const auto& f : fills_) if (f.source.address && touches(image, bytes, f.source.address, f.source.bytes()))
      { error_ = "depth clear over a color target"; return false; }
    if (!slot || slot->size != size || slot->pixels.kind != kind || slot->mode != shape.mode ||
        slot->pixels.width != shape.width || slot->pixels.height != shape.height) {
      for (auto& k : depths_) if (k.address && touches(image, bytes, k.address, k.bytes)) k = {};
      slot = nullptr;
      for (auto& k : depths_) if (!k.address) slot = &k;
      if (!slot) return true;
      slot->address = image; slot->bytes = bytes; slot->size = size; slot->mode = shape.mode;
      slot->pixels.kind = kind; slot->pixels.width = shape.width; slot->pixels.height = shape.height;
    }
    const size_t n = size_t(shape.width) * shape.height;
    if (which & 1) slot->pixels.depth.assign(n, slot->pixels.encode(z));
    if ((which & 2) && slot->pixels.has_stencil()) slot->pixels.stencil.assign(n, (uint8_t)stencil);
    return true;
  }
  // GX2CopySurface between two whole pictures of the same size and format. The tile layouts may differ.
  bool copy(const uint32_t* w) {
    const auto *from = flat(w[0], 0x74), *to = flat(w[3], 0x74);
    Source a, b;
    if (w[1] || w[2] || w[4] || w[5] || !from || !to || !describe(a, from) || !describe(b, to) ||
        a.width != b.width || a.height != b.height || a.format != b.format) { error_ = "unsupported surface copy"; return false; }
    std::vector<uint32_t> pixels;
    uint32_t color = 0;
    if (!contents(a, color, pixels)) { error_ = "copy from part of a target"; return false; }
    Fill* f = place(b);
    if (!f) { error_ = "copy over part of a target"; return false; }
    f->source = b; f->color = color; f->pixels = std::move(pixels);
    return true;
  }
  // What a surface holds now: ours if we drew it, otherwise the guest's bytes. Empty pixels mean one color.
  bool contents(const Source& s, uint32_t& color, std::vector<uint32_t>& pixels) const {
    for (const auto& f : fills_) if (f.source.address && s.overlaps(f.source)) {
      if (!(s == f.source)) return false;
      color = f.color; pixels = f.pixels;
      return true;
    }
    for (const auto& d : depths_) if (d.address && touches(s.address, s.bytes(), d.address, d.bytes)) return false;
    const aperture::Slice slice{s.pitch, s.rows, 4, s.mode == 16 ? 1u : s.mode, 0, (s.swizzle >> 8) & 7, 0, 0};
    if (!slice.valid()) return false;
    const aperture::Addressing layout(slice);
    const auto* bytes = ppc::span(s.address, s.bytes(), false);
    pixels.resize(size_t(s.width) * s.height);
    for (uint32_t y = 0; y < s.height; ++y) for (uint32_t x = 0; x < s.width; ++x) {
      const auto offset = layout.offset(x, y);
      if (offset > s.bytes() - 4) return false;
      const uint32_t v = read(bytes + offset);
      pixels[size_t(y) * s.width + x] = s.format == 0x19 ? ppc::swapped(v) : v;   // 10-bit colors are one little-endian word
    }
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
    Source s{w[0], w[1], w[2], w[3], w[4], w[5], 0, 0};
    if (w[6] || w[7] != 0x1A || !describe(s, w[7])) return false;
    auto& out = pending_[target == 4];
    out.width = s.width; out.height = s.height;
    // Snapshot when the copy is submitted. The guest can reuse its source
    // before the next swap. Never return row or macro-tile padding as pixels.
    uint32_t color = 0;
    if (!contents(s, color, out.rgba)) return false;
    if (out.rgba.empty()) out.rgba.assign(size_t(s.width) * s.height, color);
    return true;
  }
};
}  // namespace gfx
