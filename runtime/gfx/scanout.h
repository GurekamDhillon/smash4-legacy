// The renderer's surfaces: what the game draws, copies and shows. Runs on the submitting thread and never writes to
// guest memory.
//
// A color or depth surface is read from memory the first time it is drawn to, whether or not the game cleared it.
// It stays here as plain rows of pixels. When something else needs the same memory (another layout or format, a
// texture, a different target) its pixels are put back into the chip's memory (gpu_memory.h) in the console's own tile
// layout, so every view of the same bytes agrees.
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
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace gfx {
struct Surface {
  uint32_t address = 0, pitch = 0, rows = 0, mode = 0, swizzle = 0, format = 0;
  bool operator==(const Surface&) const = default;
  uint32_t bytes() const { return pitch * rows * color::bytes(format); }
  // The address the chip is given, with the bank and pipe bits mixed in.
  uint32_t base() const { return address | swizzle << 8; }
  aperture::Slice slice() const { return {pitch, rows, color::bytes(format), mode, 0, swizzle, 0, 0}; }
};
// A graphics card that can do the drawing. Pixels exist here, on the card, or both. Each side says when its copy is the
// newer one, and the other fetches it only when it needs it. Without a card the CPU draws.
struct CardCopy { uint64_t id = 0; bool stale = true, newer = false; };       // stale: the card's copy is old. newer: ours is
struct ColorSurface {
  Surface s;
  uint64_t used = 0;
  bool dirty = false;
  std::vector<uint64_t> pixels;
  CardCopy card;
  uint64_t written_frame = 0;
};
struct DepthSurface { uint32_t address = 0, bytes = 0, size = 0, mode = 0; uint64_t used = 0; bool dirty = false; latte::DepthTarget pixels; CardCopy card; };
struct CardDraw {
  std::array<ColorSurface*, 8> color{};
  std::array<bool, 8> srgb{};
  DepthSurface* depth = nullptr;
  const latte::Sampler::Targets* textures = nullptr;
  std::array<ColorSurface, 20>* surfaces = nullptr;
  const GpuMemory* memory = nullptr;
  bool preview = false;
  unsigned clear_mask = 0;
};
class Card {
public:
  virtual ~Card() = default;
  virtual bool draw(const DrawPacket& packet, const CardDraw& to) = 0;
  virtual const char* fault() const = 0;
  virtual bool read(ColorSurface& c) = 0;        // the card's pixels into ours
  virtual bool read(DepthSurface& d) = 0;
  virtual void drop(uint64_t id) = 0;            // the surface is gone
};

class Scanout {
public:
  Card* card = nullptr;
  // Off: the first thing we cannot do ends the picture, so nothing wrong is ever shown. On, for finding out what a game
  // needs: leave that one thing out, count it by name and go on. Pictures made this way may be wrong.
  bool keep_going = false;
  const std::map<std::string, uint64_t>& left_out() const { return left_out_; }
  void leave_out(const char* why) { ++left_out_[why]; }
  Scanout() = default;
  Scanout(const Scanout&) = delete;
  Scanout& operator=(const Scanout&) = delete;
  ~Scanout() { for (auto& c : colors_) let_go(c); for (auto& d : depths_) let_go(d); }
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
    error_ = nullptr; command_ = op;
    switch (op) {
      case CLEAR_COLOR: return (count == 6 && clear(w[0], w + 1)) || reject();
      case CLEAR_BOTH: return (count == 10 && clear(w[0], w + 2) && clear_depth(w[1], w[6], w[7], w[8])) || reject();
      case CLEAR_DEPTH: return (count == 5 && clear_depth(w[0], w[1], w[2], w[3])) || reject();
      case COPY_SURFACE: return (count == 7 && !w[1] && !w[2] && !w[4] && !w[5] && copy(w[0], w[3])) || reject();
      // Without antialiasing a resolve is a copy, and there is nothing to expand.
      case RESOLVE: return (count == 5 && !w[2] && !w[3] && copy(w[0], w[1])) || reject();
      case EXPAND_DEPTH: return true;
      case EXPAND_COLOR: return (count >= 2 && flat(w[0], 0x74)) || reject();
      case DEPTH_TO_TEXTURE: return (count == 5 && !w[2] && !w[3] && depth_to_texture(w[0], w[1])) || reject();
      case TO_SCREEN: return (count == 10 && queue(w)) || reject();
      case SWAP:
        if (count != 1) return reject();
        ++frame_id_;
        front_ = std::move(pending_);
        pending_ = {};
        return true;
      case INVALIDATE:
        if (count != 4) return reject();
        // Flushing the chip's own color or depth caches (bits 4 and 5, without the CPU's bit 6) changes nothing:
        // games do it between drawing a picture and using it as a texture. Flushing all of memory names no surface.
        if (((w[0] & 0x30) && !(w[0] & 0x40)) || !w[1] || w[2] >= 0x40000000) return true;
        // The game wrote over a surface we hold. What it wrote and what it left alone cannot be told apart here.
        for (const auto& c : colors_) if (c.s.address && touches(w[1], w[2], c.s.address, c.s.bytes())) return reject();
        return true;
      case STREAM_BUFFER: return (count == 3 && stream_buffer(w)) || reject();
      case STREAM_CONTEXT: return (count == 4 && stream_context(w)) || reject();
      case STREAM_SAVE:
        if (count != 3 || w[0] >= 4) return reject();
        if (saved_.size() > 256) saved_.clear();
        saved_[w[1]] = streams_[w[0]].offset;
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

  // The bridge supplies the complete state after expanding display lists. An unsupported
  // operation invalidates all output, including any partial raster writes.
  bool draw(const DrawPacket& packet) {
    const bool ok = attempt(packet);
    draws_left_out_ += ok && error_;
    return ok;
  }
  uint64_t draws_left_out() const { return draws_left_out_; }
  // For tests: every pixel of a GX2 color buffer, rows of its full width.
  bool inspect(uint32_t structure, std::vector<uint64_t>& pixels) {
    const auto* d = flat(structure, 0x80);
    Surface s;
    return valid_ && d && describe(s, d) && contents(s, pixels);
  }
  const char* render_error() const { return error_; }
  uint64_t fragments() const { return fragments_; }
  uint64_t approximate_draws() const { return approximate_; }
  uint64_t streamed() const { return streamed_; }

private:
  bool attempt(const DrawPacket& packet) {
    if (!valid_) return false;
    error_ = nullptr;
    if (packet.draw.issue != DrawIssue::ShaderExecution) return block(explain(packet.draw.issue));
    const auto& b = packet.bindings;
    if (b.stream_out) {
      if (!stream(packet)) return false;
      if (error_) return true;                                        // left out, see keep_going
      if (b.clip >> 22 & 1) return true;                              // only the vertices were wanted
    } else if (b.clip >> 22 & 1) return true;                         // nothing can come out of this
    ++clock_;
    // Textures first: a surface that a texture sees in another way goes to memory. The targets of this draw come after,
    // so sampling one of them is refused.
    for (uint32_t i = 0; i < packet.draw.shaders[1].sampler_count && i < DrawPacket::sampler_slots; ++i) {
      const auto* entry = ppc::span(packet.draw.shaders[1].samplers + i * 12 + 8, 4, false);
      const uint32_t slot = entry ? read(entry) : DrawPacket::sampler_slots;
      if (slot < DrawPacket::sampler_slots) expose(b.stages[1].textures[slot]);
    }
    latte::Targets targets;
    std::array<Color*, 8> color{};
    for (size_t i = 0; i < b.color.size(); ++i) {
      const auto& t = b.color[i];
      if (!t.address || !(b.channel_masks >> (4 * i) & 15) || (b.color_control & 16)) continue;
      const unsigned format = t.info >> 2 & 63, number = t.info >> 12 & 15, mode = t.info >> 8 & 15;
      // Only the diagnostic preview approximates signed normalized surfaces
      // with unsigned storage. Preserve strict rejection for accuracy tests.
      const bool approx = card && keep_going && number == 1 && (format == color::RGBA8 || format == color::RGB10A2);
      if (t.view || !color::bytes(format) || (t.info >> 16 & 15) || (!approx && number != (color::is_float(format) ? 7u : number == 6 ? 6u : 0u)))
        return block("unsupported color target");
      // A new preview target will be cleared below. Its old storage may
      // still refer to an unreadable depth surface from an earlier scene.
      if (!(color[i] = target(from_registers(t.address, t.size, mode, format), !approx)))
        return block("color target layout or memory");
      targets.color[i] = {&color[i]->pixels, color[i]->s.pitch, color[i]->s.rows, format, number == 6};
    }
    Depth* depth = nullptr;
    if (b.depth_control & 3) {
      const auto& d = b.depth;
      if (d.view || !latte::DepthTarget::known(d.info & 7)) return block("unsupported depth target");
      if (!(depth = depth_target(d.address, d.size, d.info >> 15 & 15, d.info & 7))) return block("depth target layout or memory");
      targets.depth = &depth->pixels;
    }
    for (size_t i = 0; i < 8; ++i) for (size_t j = 0; j < i; ++j) if (color[i] && color[i] == color[j]) return block("one surface as two targets");
    for (size_t i = 0; i < 8; ++i) if (color[i] && !color[i]->s.address) return block("color targets share memory");
    if (depth && !depth->address) return block("depth and color targets share memory");
    if (!depth && std::none_of(color.begin(), color.end(), [](auto* c) { return c != nullptr; })) return true;   // no effect

    std::array<latte::Sampler::Picture, colors> pictures;
    latte::Sampler::Targets ranges{};
    static_assert(colors + depths <= std::tuple_size_v<latte::Sampler::Targets>);
    for (size_t i = 0; i < colors_.size(); ++i) {
      const auto& c = colors_[i];
      if (!c.s.address) continue;
      const bool drawn = std::find(color.begin(), color.end(), &c) != color.end();
      pictures[i] = {c.pixels.data(), c.s.base(), c.s.pitch, c.s.rows, c.s.format, c.s.mode, i + 1};
      ranges[i] = {c.s.address, c.s.bytes(), drawn ? nullptr : &pictures[i], !c.dirty && !drawn};
    }
    for (size_t i = 0; i < depths_.size(); ++i) if (depths_[i].address)
      ranges[colors + i] = {depths_[i].address, depths_[i].bytes, nullptr, !depths_[i].dirty && &depths_[i] != depth};
    targets.textures = &ranges;
    targets.memory = &memory_;
    if (card) {
      CardDraw to{color, {}, depth, &ranges, &colors_, &memory_, keep_going};
      // The unsigned preview cannot preserve negative contributions from
      // this full-screen composite. Repeated blends would saturate to white.
      const bool signed_source = (b.stages[1].textures[0][4] & 255) == 0x55;
      const bool signed_target = ((b.color[0].info >> 12) & 15) == 1;
      const bool over = (b.blend[0] & 0x1fff) == 0x501;
      if (keep_going && signed_source && signed_target && over &&
          packet.draw.shape == 6 && packet.draw.count == 3)
        return block("signed full-screen composite");
      for (unsigned i = 0; i < color.size(); ++i) {
        to.srgb[i] = targets.color[i].srgb;
        // In preview mode an unsupported background pass may leave an
        // old scene behind. Only reset a signed attachment on first use.
        if (keep_going && color[i] && ((b.color[i].info >> 12) & 15) == 1 &&
            color[i]->written_frame != frame_id_) to.clear_mask |= 1u << i;
      }
      if (!card->draw(packet, to)) return block(card->fault());
      for (auto* c : color) if (c) { c->written_frame = frame_id_; c->dirty = true; c->card.newer = true; c->card.stale = false; }
      if (depth) { depth->dirty = true; depth->card.newer = true; depth->card.stale = false; }
      return true;
    }
    latte::Raster raster(packet);
    if (!raster.submit(targets)) return block(raster.fault);
    for (auto* c : color) if (c) c->dirty = true;
    if (depth) depth->dirty = true;
    fragments_ += raster.fragments;
    approximate_ += raster.approximate();
    return true;
  }

  using Color = ColorSurface;
  using Depth = DepthSurface;
  struct Stream { uint32_t address = 0, bytes = 0, offset = 0; bool known = false; };
  static constexpr size_t colors = 20, depths = 8;
  std::array<Color, colors> colors_{};
  uint64_t frame_id_ = 1;
  std::array<Depth, depths> depths_{};
  std::array<Stream, 4> streams_{};
  std::map<uint32_t, uint32_t> saved_;           // stream structure -> how far it had been filled
  GpuMemory memory_;
  std::array<Image, 2> pending_{}, front_{};
  bool valid_ = true;
  const char* error_ = nullptr;
  uint32_t command_ = 0;
  std::map<std::string, uint64_t> left_out_;
  uint64_t draws_left_out_ = 0, fragments_ = 0, clock_ = 0, approximate_ = 0, streamed_ = 0;
  std::vector<uint8_t> scratch_, tiled_;

  bool block(const char* reason) { error_ = reason; return reject(); }
  bool reject() {
    if (keep_going) { ++left_out_[error_ ? std::string(error_) : "graphics command " + std::to_string(command_)]; return true; }
    valid_ = false;
    return false;
  }
  static uint32_t read(const uint8_t* p) {
    uint32_t word;
    std::memcpy(&word, p, 4);
    return ppc::swapped(word);
  }
  static bool touches(uint32_t at, uint32_t bytes, uint32_t address, uint32_t size) {
    return uint64_t(at) < uint64_t(address) + size && uint64_t(address) < uint64_t(at) + bytes;
  }

  // ---- surfaces ----
  static Surface from_registers(uint32_t base, uint32_t size, uint32_t mode, uint32_t format) {
    const uint32_t pitch = ((size & 1023) + 1) * 8, tiles = (size >> 10 & 0xFFFFF) + 1;
    const bool macro = surface::macro_tiled(mode);
    return {macro ? base & ~2047u : base, pitch, uint32_t(uint64_t(tiles) * 64 / pitch), mode, macro ? base >> 8 & 7 : 0, format};
  }
  // Our pixels, up to date.
  template <typename T> bool sync(T& t) {
    if (!t.card.newer) return true;
    if (!card || !card->read(t)) return false;
    t.card.newer = false; t.card.stale = false;
    return true;
  }
  template <typename T> void changed(T& t) {
    if constexpr (requires { t.written_frame; }) t.written_frame = frame_id_;
    t.dirty = true; t.card.stale = true; t.card.newer = false;
  }
  template <typename T> void let_go(T& t) { if (card && t.card.id) card->drop(t.card.id); t = {}; }
  // Puts a color surface back into memory in the console's layout.
  bool store(Color& c) {
    if (!c.dirty) return true;
    if (!sync(c)) return false;
    const aperture::Slice slice = c.s.slice();
    const aperture::Addressing layout(slice);
    tiled_.resize(slice.size());
    for (uint32_t y = 0; y < c.s.rows; ++y) for (uint32_t x = 0; x < c.s.pitch; ++x) {
      const uint64_t v = c.pixels[size_t(y) * c.s.pitch + x];
      const uint32_t at = layout.offset(x, y);
      for (uint32_t i = 0; i < slice.bytes; ++i) tiled_[at + i] = uint8_t(v >> (8 * i));
    }
    c.dirty = false;
    return memory_.write(c.s.address, tiled_.data(), (uint32_t)slice.size());
  }
  // Depth goes back for the kinds that a texture can read. The others cannot be read as bytes until drawn over.
  bool store(Depth& d) {
    if (!d.dirty) return true;
    d.dirty = false;
    const auto& p = d.pixels;
    if ((p.kind == 1 || p.kind == 6) && !sync(d)) return false;
    if ((p.kind != 1 && p.kind != 6) || p.depth.empty()) return memory_.lose(d.address, d.bytes);
    const aperture::Slice slice{p.width, p.height, p.kind == 1 ? 2u : 4u, d.mode, 0, 0, 1, 0};
    if (!slice.valid()) return memory_.lose(d.address, d.bytes);
    const aperture::Addressing layout(slice);
    tiled_.resize(slice.size());
    for (uint32_t y = 0; y < p.height; ++y) for (uint32_t x = 0; x < p.width; ++x) {
      const uint32_t v = p.depth[size_t(y) * p.width + x], at = layout.offset(x, y);
      for (uint32_t i = 0; i < slice.bytes; ++i) tiled_[at + i] = uint8_t(v >> (8 * i));
    }
    return memory_.write(d.address, tiled_.data(), (uint32_t)slice.size());
  }
  // Another use of this memory: whatever we hold there goes back, and is let go unless it is only being looked at.
  bool release(uint32_t at, uint32_t bytes, bool forget = true) {
    bool ok = true;
    for (auto& c : colors_) if (c.s.address && touches(at, bytes, c.s.address, c.s.bytes())) { ok &= store(c); if (forget) let_go(c); }
    for (auto& d : depths_) if (d.address && touches(at, bytes, d.address, d.bytes)) { ok &= store(d); if (forget) let_go(d); }
    return ok;
  }
  static bool sensible(const Surface& s) {
    return s.address && s.pitch && s.pitch <= 8192 && s.rows && s.rows <= 8192 && color::bytes(s.format) && s.slice().valid() &&
           s.slice().size() <= 256 * 1024 * 1024 && ppc::span(s.address, s.bytes(), false);
  }
  // The surface as a target. Its old contents are read unless they are about to be replaced.
  Color* target(const Surface& s, bool contents = true) {
    for (auto& c : colors_) if (c.s == s) { c.used = clock_; return &c; }
    if (!sensible(s) || !release(s.address, s.bytes())) return nullptr;
    Color* slot = nullptr;
    for (auto& c : colors_) if (!c.s.address) slot = &c;
    if (!slot) {
      slot = &*std::min_element(colors_.begin(), colors_.end(), [](auto& a, auto& b) { return a.used < b.used; });
      if (!store(*slot)) return nullptr;
    }
    let_go(*slot);
    if (contents && !load(s, slot->pixels)) return nullptr;
    if (!contents) slot->pixels.assign(size_t(s.pitch) * s.rows, 0);
    slot->s = s; slot->used = clock_;
    return slot;
  }
  bool load(const Surface& s, std::vector<uint64_t>& pixels) {
    const auto* bytes = memory_.read(s.address, s.bytes(), scratch_);
    if (!bytes) return false;
    const aperture::Slice slice = s.slice();
    const aperture::Addressing layout(slice);
    pixels.resize(size_t(s.pitch) * s.rows);
    for (uint32_t y = 0; y < s.rows; ++y) for (uint32_t x = 0; x < s.pitch; ++x) {
      const uint32_t at = layout.offset(x, y);
      uint64_t v = 0;
      for (uint32_t i = 0; i < slice.bytes; ++i) v |= uint64_t(bytes[at + i]) << (8 * i);
      pixels[size_t(y) * s.pitch + x] = v;
    }
    return true;
  }
  static uint32_t size_word(uint32_t pitch, uint32_t rows) { return (pitch / 8 - 1) | (pitch * rows / 64 - 1) << 10; }
  Depth* depth_target(uint32_t address, uint32_t size, uint32_t mode, uint32_t kind, bool contents = true) {
    for (auto& d : depths_) if (d.address && d.address == address && d.size == size && d.mode == mode && d.pixels.kind == kind) { d.used = clock_; return &d; }
    const uint32_t pitch = ((size & 1023) + 1) * 8, rows = uint32_t(uint64_t((size >> 10 & 0xFFFFF) + 1) * 64 / pitch);
    const uint32_t each = kind == 1 ? 2 : kind == 7 ? 8 : 4, bytes = pitch * rows * each;
    if (!address || !rows || rows > 8192 || pitch > 8192 || !ppc::span(address, bytes, false) || !release(address, bytes)) return nullptr;
    std::vector<uint32_t> depth;
    if (contents) {
      // Memory nobody drew to yet. Only plain depth can be read from bytes.
      const aperture::Slice slice{pitch, rows, each, mode, 0, 0, 1, 0};
      const auto* old = (kind == 1 || kind == 6) && slice.valid() ? memory_.read(address, bytes, scratch_) : nullptr;
      if (!old) return nullptr;
      const aperture::Addressing layout(slice);
      depth.resize(size_t(pitch) * rows);
      for (uint32_t y = 0; y < rows; ++y) for (uint32_t x = 0; x < pitch; ++x) {
        const uint32_t at = layout.offset(x, y);
        uint32_t v = 0;
        for (uint32_t i = 0; i < each; ++i) v |= uint32_t(old[at + i]) << (8 * i);
        if (kind == 6 && v > 0x3F800000) return nullptr;             // not a depth between 0 and 1
        depth[size_t(y) * pitch + x] = v;
      }
    }
    Depth* slot = nullptr;
    for (auto& d : depths_) if (!d.address) slot = &d;
    if (!slot) {
      slot = &*std::min_element(depths_.begin(), depths_.end(), [](auto& a, auto& b) { return a.used < b.used; });
      if (!store(*slot)) return nullptr;
    }
    let_go(*slot);
    slot->address = address; slot->bytes = bytes; slot->size = size; slot->mode = mode; slot->used = clock_;
    slot->pixels.kind = kind; slot->pixels.width = pitch; slot->pixels.height = rows;
    slot->pixels.depth = std::move(depth);
    return slot;
  }
  // A texture may look at a surface we hold. Unless it is exactly that surface, it reads it through memory.
  void expose(const std::array<uint32_t, 7>& t) {
    if (!t[2]) return;
    const uint32_t format = t[1] >> 26, block = surface::compressed(format) ? 4 : 1;
    const uint32_t columns = (1 + (t[0] >> 8 & 2047)) * 8 / block, rows = ((1 + (t[1] & 8191)) + 63) / block + 64;
    const uint32_t bytes = uint32_t(std::min<uint64_t>(uint64_t(columns) * rows * surface::bits(format) / 8, 1u << 28));
    for (const uint32_t at : {t[2] & ~2047u, (t[5] & 15) ? t[3] & ~2047u : 0u}) {
      if (!at) continue;
      for (auto& c : colors_) if (c.s.address && touches(at, bytes, c.s.address, c.s.bytes()) &&
          !(c.s.base() == t[2] && c.s.format == format && c.s.mode == (t[0] >> 3 & 15) && !(t[5] & 15))) store(c);
      for (auto& d : depths_) if (d.address && touches(at, bytes, d.address, d.bytes)) store(d);
    }
  }

  // ---- clears, copies and the screen ----
  // GX2Surface, the first part of a color, depth or texture structure.
  static const uint8_t* flat(uint32_t address, uint32_t bytes) {
    const auto* d = address ? ppc::span(address, bytes, false) : nullptr;
    return d && read(d) == surface::D2 && read(d + 12) == 1 && !read(d + 24) ? d : nullptr;
  }
  static bool describe(Surface& s, uint32_t image, uint32_t width, uint32_t height, uint32_t pitch, uint32_t mode, uint32_t swizzle, uint32_t format) {
    if (!image || !width || !height || width > 8192 || height > 8192 || !color::bytes(format & 63) || !mode || mode > 16) return false;
    const auto l = surface::level({surface::D2, width, height, 1, format & 63, 0, mode, false, false}, 0);
    const bool macro = surface::macro_tiled(mode) && (swizzle & 0xFF0000);
    s = {image, pitch, l.height, l.mode, macro ? swizzle >> 8 & 7 : 0, format & 63};
    return pitch == l.pitch && l.height >= height && (!surface::macro_tiled(mode) || !(image & 2047)) && sensible(s);
  }
  static bool describe(Surface& s, const uint8_t* d) {
    return describe(s, read(d + 36), read(d + 4), read(d + 8), read(d + 60), read(d + 48), read(d + 52), read(d + 20)) && read(d + 32) >= s.bytes();
  }
  bool clear(uint32_t address, const uint32_t* channels) {
    const auto* d = flat(address, 0x80);
    Surface s;
    if (!d || read(d + 0x74) || read(d + 0x78) || read(d + 0x7C) != 1 || !describe(s, d)) return false;
    const uint32_t type = read(d + 20) >> 8 & 15;
    if (type != (color::is_float(s.format) ? 8u : type == 4 ? 4u : 0u)) return false;
    latte::Vec value;
    for (unsigned i = 0; i < 4; ++i) {
      value[i] = std::bit_cast<float>(channels[i]);
      if (!std::isfinite(value[i])) return false;
      // Whether a clear color is converted to sRGB has not been checked. Black and white are the same either way.
      if (type == 4 && i < 3 && value[i] != 0 && value[i] != 1) { error_ = "sRGB clear to a color other than black or white"; return false; }
    }
    ++clock_;
    Color* c = target(s, false);
    if (!c) return false;
    std::fill(c->pixels.begin(), c->pixels.end(), color::pack(s.format, value));
    changed(*c);
    return true;
  }
  // A depth buffer we cannot describe is only put aside: a later draw that tests against it is refused by name.
  bool clear_depth(uint32_t address, uint32_t value, uint32_t stencil, uint32_t which) {
    const auto* d = flat(address, 0x80);
    if (!d) return true;
    const uint32_t format = read(d + 20), image = read(d + 36);
    const uint32_t kind = format == 5 ? 1 : format == 0x11 ? 3 : format == 0x80E ? 6 : format == 0x81C ? 7 : 0;
    const surface::Shape shape{surface::D2, read(d + 4), read(d + 8), 1, format, 0, read(d + 48), false, false};
    const bool plain = kind && image && !(image & 255) && !read(d + 0x74) && !read(d + 0x78) && read(d + 0x7C) == 1 && shape.width &&
                       shape.width <= 8192 && shape.height && shape.height <= 8192 && shape.mode && shape.mode < 16;
    const auto l = plain ? surface::level(shape, 0) : surface::Level{};
    const float z = std::bit_cast<float>(value);
    if (!plain || !l.size || l.size > 256 * 1024 * 1024 || !std::isfinite(z)) {
      for (auto& k : depths_) if (k.address && k.address == image) let_go(k);
      return true;
    }
    ++clock_;
    Depth* slot = depth_target(image, size_word(l.pitch, l.height), shape.mode, kind, false);
    if (!slot) return true;
    const size_t n = size_t(l.pitch) * l.height;
    if (which != 3 && !sync(*slot)) return false;
    if (which & 1) slot->pixels.depth.assign(n, slot->pixels.encode(z));
    if ((which & 2) && slot->pixels.has_stencil()) slot->pixels.stencil.assign(n, (uint8_t)stencil);
    changed(*slot);
    return true;
  }
  // GX2CopySurface between two whole pictures of the same size and format. The tile layouts may differ.
  bool copy(uint32_t source, uint32_t destination) {
    const auto *from = flat(source, 0x74), *to = flat(destination, 0x74);
    Surface a, b;
    if (!from || !to || !describe(a, from) || !describe(b, to) || a.format != b.format ||
        read(from + 4) != read(to + 4) || read(from + 8) != read(to + 8)) { error_ = "unsupported surface copy"; return false; }
    if (touches(a.address, a.bytes(), b.address, b.bytes())) return a == b || (error_ = "copy between overlapping surfaces", false);
    ++clock_;
    const uint32_t width = read(from + 4), height = read(from + 8);
    std::vector<uint64_t> pixels;
    if (!contents(a, pixels)) { error_ = "copy source is not readable"; return false; }
    Color* c = target(b);
    if (!c || !sync(*c)) { error_ = "copy destination layout or memory"; return false; }
    for (uint32_t y = 0; y < height; ++y) std::copy_n(&pixels[size_t(y) * a.pitch], width, &c->pixels[size_t(y) * b.pitch]);
    changed(*c);
    return true;
  }
  // A depth buffer's values as an ordinary picture of the same format.
  bool depth_to_texture(uint32_t source, uint32_t destination) {
    const auto *from = flat(source, 0x80), *to = flat(destination, 0x74);
    Surface b;
    if (!from || !to || !describe(b, to) || (b.format != color::R32F && b.format != color::R16) || (read(from + 20) & 63) != b.format ||
        read(from + 4) != read(to + 4) || read(from + 8) != read(to + 8)) { error_ = "unsupported depth copy"; return false; }
    const surface::Shape shape{surface::D2, read(from + 4), read(from + 8), 1, read(from + 20), 0, read(from + 48), false, false};
    const auto l = surface::level(shape, 0);
    ++clock_;
    Depth* d = depth_target(read(from + 36), size_word(l.pitch, l.height), shape.mode, b.format == color::R16 ? 1 : 6);
    if (!d || !sync(*d) || touches(d->address, d->bytes, b.address, b.bytes())) { error_ = "depth copy source"; return false; }
    Color* c = target(b);
    if (!c || !sync(*c)) { error_ = "copy destination layout or memory"; return false; }
    for (uint32_t y = 0; y < shape.height; ++y) std::copy_n(&d->pixels.depth[size_t(y) * d->pixels.width], shape.width, &c->pixels[size_t(y) * b.pitch]);
    changed(*c);
    return true;
  }
  // What a surface holds now, without making it a target.
  bool contents(const Surface& s, std::vector<uint64_t>& pixels) {
    for (auto& c : colors_) if (c.s == s) { if (!sync(c)) return false; pixels = c.pixels; return true; }
    return release(s.address, s.bytes(), false) && load(s, pixels);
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
    Surface s;
    if (w[6] || (w[7] != 0x1A && w[7] != 0x41A) || w[1] > 1920 || w[2] > 1080 || !describe(s, w[0], w[1], w[2], w[3], w[4], w[5], w[7])) return false;
    // Snapshot when the copy is submitted. The guest can reuse its source
    // before the next swap. Never return row or tile padding as pixels.
    std::vector<uint64_t> pixels;
    if (!contents(s, pixels)) return false;
    auto& out = pending_[target == 4];
    out.width = w[1]; out.height = w[2];
    out.rgba.resize(size_t(out.width) * out.height);
    for (uint32_t y = 0; y < out.height; ++y) for (uint32_t x = 0; x < out.width; ++x)
      out.rgba[size_t(y) * out.width + x] = ppc::swapped(uint32_t(pixels[size_t(y) * s.pitch + x]));
    return true;
  }

  // ---- vertices that go back to memory ----
  // GX2OutputStream: bytes, address, stride, then a GX2RBuffer {flags, element size, elements, address}, then the context.
  bool stream_buffer(const uint32_t* w) {
    if (w[0] >= 4) return false;
    const auto* d = w[1] ? ppc::span(w[1], 32, false) : nullptr;
    auto& s = streams_[w[0]];
    s = {};
    if (!d) return true;
    s.address = read(d + 4); s.bytes = read(d);
    if (!s.address) { s.address = read(d + 24); s.bytes = read(d + 16) * read(d + 20); }
    return true;
  }
  // Mode 0 goes on where the saved context stopped, 1 starts over, 2 starts at the offset given instead of a stream.
  bool stream_context(const uint32_t* w) {
    if (w[0] >= 4 || w[2] > 2) return false;
    auto& s = streams_[w[0]];
    s.known = true;
    if (w[2] == 1) s.offset = 0;
    else if (w[2] == 2) s.offset = w[1];
    else {
      const auto at = saved_.find(w[1]);
      s.known = at != saved_.end();
      if (s.known) s.offset = at->second;
    }
    return true;
  }
  bool stream(const DrawPacket& packet) {
    const auto& draw = packet.draw;
    const auto& b = packet.bindings;
    if (b.mode > 1) return block("stream output from a geometry shader");
    // Separate points and triangles keep their order. Strips and fans would have to be taken apart.
    if (draw.shape != 1 && draw.shape != 4) return block("stream output of this primitive type");
    const auto* d = ppc::span(draw.shaders[0].descriptor, 0x134, false);
    if (!d || !read(d + 0x110)) return block("stream output without a stream shader");
    std::array<uint32_t, 4> stride;
    for (unsigned i = 0; i < 4; ++i) stride[i] = read(d + 0x114 + 4 * i);
    const uint64_t total = uint64_t(draw.count) * draw.instances;
    if (total > 1048576 || (draw.shape == 4 && draw.count % 3)) return block("stream output batch");
    latte::Shader shader(packet, 0);
    shader.memory = &memory_;
    shader.streams_only = true;
    latte::Output out;
    std::array<std::vector<uint8_t>, 4> bytes;
    unsigned touched = 0;
    uint32_t vertex = 0;
    for (uint32_t instance = 0; instance < draw.instances; ++instance) for (uint32_t i = 0; i < draw.count; ++i, ++vertex) {
      uint32_t id = draw.first + i;
      if (draw.indexed) {
        const unsigned width = draw.index_format & 1 ? 4 : 2;
        const auto* p = ppc::span(draw.indices + i * width, width, false);
        if (!p) return block("unmapped index");
        uint32_t index = 0;
        for (unsigned j = 0; j < width; ++j) index = index << 8 | p[draw.index_format < 2 ? width - 1 - j : j];
        if (b.restart_set && index == b.restart) return block("restart inside primitive list");
        id = draw.first + index;
      }
      if (!shader.vertex(id, instance, out)) return block(shader.fault);
      for (const auto& word : shader.stream) {
        auto& to = bytes[word.buffer];
        const uint32_t step = stride[word.buffer];
        if (!step || step % 4 || step > 1024 || word.offset + 4 > step) return block("stream output outside its vertex");
        // Bytes the shader leaves out keep what memory has, so start from there.
        if (!(touched >> word.buffer & 1)) {
          const auto& s = streams_[word.buffer];
          const uint64_t size = total * step;
          if (!s.address || !s.known) return block("stream buffer or its position never set");
          if (s.offset + size > s.bytes) return block("stream buffer is full");
          const auto* old = memory_.read(s.address + s.offset, (uint32_t)size, scratch_);
          if (!old) return block("stream buffer memory");
          to.assign(old, old + size);
          touched |= 1u << word.buffer;
        }
        for (unsigned k = 0; k < 4; ++k) to[size_t(vertex) * step + word.offset + k] = uint8_t(word.value >> (8 * k));   // the chip's byte order
      }
    }
    for (unsigned i = 0; i < 4; ++i) if (touched >> i & 1) {
      auto& s = streams_[i];
      if (!release(s.address + s.offset, (uint32_t)bytes[i].size()) || !memory_.write(s.address + s.offset, bytes[i].data(), (uint32_t)bytes[i].size()))
        return block("stream buffer memory");
      s.offset += (uint32_t)bytes[i].size();
    }
    streamed_ += total;
    return true;
  }
};
}  // namespace gfx
