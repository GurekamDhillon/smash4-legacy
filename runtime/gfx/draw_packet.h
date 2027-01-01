// Numeric GX2 bindings at submission time. No guest pointers escape as host
// pointers. See tests/gfx/draw_bridge.md for layouts and validation scope.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "commands.h"
#include "surface.h"
#include "../ppc/ppc.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdio>
#include <cstring>
#include <string>

namespace gfx {
enum class DrawIssue {
  BadStream, EmptyDraw, IndexFormat, IndexRange, ColorTarget, DepthTarget,
  VertexShader, PixelShader, GeometryShader, Reflection, UniformBlock, Texture, Sampler,
  FetchProgram, FetchFormat, AttributeBuffer, AttributeRange, ShaderExecution, Rendered, Count
};
inline const char* explain(DrawIssue issue) {
  switch (issue) {
    case DrawIssue::BadStream: return "repair the command stream or display list";
    case DrawIssue::EmptyDraw: return "check vertex and instance counts";
    case DrawIssue::IndexFormat: return "implement this index encoding";
    case DrawIssue::IndexRange: return "check index bytes, restart and base vertex";
    case DrawIssue::ColorTarget: return "bind a mapped color target and check its size register";
    case DrawIssue::DepthTarget: return "bind a depth target for depth or stencil testing";
    case DrawIssue::VertexShader: return "check the vertex descriptor and program span";
    case DrawIssue::PixelShader: return "check the pixel descriptor and program span";
    case DrawIssue::GeometryShader: return "check geometry and vertex-copy programs";
    case DrawIssue::Reflection: return "check the shader resource table count and address";
    case DrawIssue::UniformBlock: return "bind the declared uniform block and verify its byte count";
    case DrawIssue::Texture: return "bind a mapped texture at the declared sampler location";
    case DrawIssue::Sampler: return "bind sampler registers at the declared location";
    case DrawIssue::FetchProgram: return "check fetch record count, location and instance divisor";
    case DrawIssue::FetchFormat: return "implement this fetch element format";
    case DrawIssue::AttributeBuffer: return "bind a mapped attribute buffer for the fetch record";
    case DrawIssue::AttributeRange: return "check stride, fetch offset and last referenced element";
    case DrawIssue::ShaderExecution: return "execute the bound Latte shaders before rasterization";
    case DrawIssue::Rendered: return "draw executed on the CPU";
    default: return "unknown draw issue";
  }
}

struct DrawPacket {
  static constexpr uint32_t slots = 16;
  static constexpr uint32_t sampler_slots = 18;
  struct Buffer { uint32_t address, bytes, stride; };
  struct Target { uint32_t address, size, view, info; };
  struct Shader {
    uint32_t descriptor, mode, block_count, blocks, sampler_count, samplers;
    Buffer program, copy_program;
  };
  struct Attribute {
    uint32_t location, slot, offset, format, channels, endian, divisor, bytes;
  };
  struct Stage {
    uint32_t descriptor;
    std::array<Buffer, slots> blocks;
    std::array<std::array<uint32_t, 7>, sampler_slots> textures;
    std::array<std::array<uint32_t, 3>, sampler_slots> samplers;
    std::bitset<sampler_slots> sampler_set;
    std::array<uint32_t, 1024> registers;
    std::bitset<1024> register_set;
  };
  struct Bindings {
    std::array<Stage, 3> stages;
    std::array<Buffer, slots> buffers;
    std::array<Target, 8> color;
    Target depth;
    uint32_t context, mode, fetch, elements, divisor[2], depth_control, restart;
    bool restart_set;
    std::array<uint32_t, 6> viewport;
    std::array<uint32_t, 2> scissor;
    std::array<uint32_t, 8> blend;
    uint32_t color_control, channel_masks;
    uint32_t alpha_test, alpha_to_mask, polygon, clip, stream_out;
    uint32_t alpha_reference;                    // float bits
    std::array<uint32_t, 4> blend_color;         // float bits
    uint32_t point_size, line_width;             // half of it in sixteenths of a pixel; points: height, then width
    std::array<uint32_t, 5> polygon_offset;      // float bits: slope in sixteenths and constant for the front, both for the back, limit
    std::array<uint32_t, 2> stencil_masks;       // front, back: reference, then test mask << 8 and write mask << 16
    bool blend_color_set, stencil_masks_set;
    // Another context was loaded: what the game does not set again has values we did not see.
    bool inherited;
    std::bitset<TESS_MAX + 1> written;
    bool special;
  };
  struct Draw {
    uint64_t serial;
    bool indexed;
    uint32_t shape, count, first, instances, index_format, indices, max_vertex;
    std::array<Shader, 3> shaders;
    std::array<Attribute, 32> inputs;
    DrawIssue issue;
    uint32_t stage, slot;
    // The first issue besides bytes that a buffer lacks. ShaderExecution if there is none.
    DrawIssue firm;
    bool lacks_block, lacks_buffer, past_end;    // bytes of a uniform block, a whole vertex buffer, some vertices
    // The game's index FFFF starts a new strip although the number set for that is FFFFFFFF, the one a context starts
    // with. Only taken so when there is no vertex with that number.
    bool short_restart;
    bool unbound;                                // the vertex program declares an input that nothing is bound to
  };

  Bindings bindings{};
  Draw draw{};

  // AttributeRange does not stop a draw: the chip reads vertices past the end of their buffer as zero
  // (SQ_VTX_CONSTANT_WORD2.CLAMP_X in the register reference). Only a few megabytes past it, so that a wrong number
  // does not fill memory.
  static constexpr uint32_t beyond = 4u << 20;
  // assume: what a uniform block or a vertex buffer lacks may count as zero, see latte::Shader::assume.
  bool runs(bool assume = false) const { return assume ? draw.firm == DrawIssue::ShaderExecution : draw.issue == DrawIssue::ShaderExecution || draw.issue == DrawIssue::AttributeRange; }
  DrawIssue obstacle(bool assume) const { return assume ? draw.firm : draw.issue; }
  bool restarts(uint32_t index) const { return bindings.restart_set && (index == bindings.restart || (draw.short_restart && index == 0xFFFF)); }
  // Numbers only, for a report.
  std::string describe() const {
    char text[256];
    const auto& b = bindings;
    std::snprintf(text, sizeof text, "shape %u, %u corners, first %d, index type %d, restart %X, %u copies, largest vertex %u, programs %X and %X, depth %X, polygon %X, masks %X", draw.shape, draw.count, int(draw.first),
                  draw.indexed ? int(draw.index_format) : -1, b.restart_set ? b.restart : 0, draw.instances, draw.max_vertex, draw.shaders[0].descriptor, draw.shaders[1].descriptor, b.depth_control, b.polygon, b.channel_masks);
    std::string all = text;
    for (const auto& a : draw.inputs) if (a.bytes) {
      const auto& v = b.buffers[a.slot < slots ? a.slot : 0];
      std::snprintf(text, sizeof text, "; input %u from buffer %u, %u bytes, stride %u, at %u, format %X", a.location, a.slot, v.bytes, v.stride, a.offset, a.format);
      if (all.size() < 900) all += text;
    }
    return all;
  }

  // Scan at draw time, after any guest modifications since binding. Keep
  // the first failure while collecting the other inspectable metadata.
  void collect(const Bindings& active, uint64_t serial, bool indexed, const uint32_t* w, bool broken) {
    bindings = active;
    draw = {};
    draw.serial = serial; draw.indexed = indexed; draw.shape = w[0]; draw.count = w[1];
    draw.first = w[indexed ? 4 : 2]; draw.instances = w[indexed ? 5 : 3];
    if (indexed) { draw.index_format = w[2]; draw.indices = w[3]; }
    draw.issue = draw.firm = broken ? DrawIssue::BadStream : DrawIssue::ShaderExecution;
    if (!draw.count || !draw.instances) problem(DrawIssue::EmptyDraw);
    else indices();
    // With the rasterizer off only the vertex shader runs: skinning into a stream buffer, for example.
    const bool pixels = !(bindings.clip >> 22 & 1);
    if (pixels) targets();
    shader(0);
    if (pixels) shader(1);
    if (bindings.mode == 2) shader(2);
    fetch();
    inputs();
  }

private:
  static uint32_t word(const uint8_t* p) {
    uint32_t value;
    std::memcpy(&value, p, 4);
    return ppc::swapped(value);
  }
  static bool mapped(uint32_t address, uint64_t bytes) {
    return address && bytes && bytes <= UINT32_MAX && ppc::span(address, (uint32_t)bytes, false);
  }
  bool short_index_ = false;                     // an index FFFF of 16 bits that is no restart
  uint32_t without_ = 0;                         // the largest vertex if it were one
  void problem(DrawIssue issue, uint32_t stage = 0, uint32_t slot = 0, bool firm = true) {
    if (firm && issue != DrawIssue::AttributeRange && draw.firm == DrawIssue::ShaderExecution) draw.firm = issue;
    if (draw.issue == DrawIssue::ShaderExecution || (draw.issue == DrawIssue::AttributeRange && issue != DrawIssue::AttributeRange)) {
      draw.issue = issue; draw.stage = stage; draw.slot = slot;
    }
  }
  void indices() {
    short_index_ = false; without_ = 0;
    if (!draw.indexed) {
      if (draw.count - 1 > UINT32_MAX - draw.first) return problem(DrawIssue::IndexRange);
      draw.max_vertex = draw.first + draw.count - 1;
      return;
    }
    const auto type = draw.index_format;
    if (type != 0 && type != 1 && type != 4 && type != 9) return problem(DrawIssue::IndexFormat);
    const uint32_t width = type & 1 ? 4 : 2;
    if (draw.count > 1048576 || !mapped(draw.indices, uint64_t(draw.count) * width))
      return problem(DrawIssue::IndexRange);
    const auto* data = ppc::span(draw.indices, draw.count * width, false);
    const Found f = width == 4 ? type < 2 ? find<uint32_t, false>(data) : find<uint32_t, true>(data) : type < 2 ? find<uint16_t, false>(data) : find<uint16_t, true>(data);
    if (!f.any) return problem(DrawIssue::EmptyDraw);
    const int64_t first = int32_t(draw.first);
    if (f.low + first < 0 || f.high + first > UINT32_MAX) return problem(DrawIssue::IndexRange);
    draw.max_vertex = uint32_t(f.high + first);
    short_index_ = f.last && bindings.restart == 0xFFFFFFFF;
    without_ = !short_index_ ? draw.max_vertex : f.others ? uint32_t(f.below + first) : 0;
  }
  // The smallest and the largest index besides restarts. last: some are FFFF. below: the largest without those, if there
  // are others. No branches, so that the compiler can take many at once: a frame has hundreds of thousands.
  struct Found { bool any, last, others; int64_t low, high, below; };
  template <typename T, bool Swap> Found find(const uint8_t* data) const {
    const T skip = T(bindings.restart);
    const bool restarts = bindings.restart_set && bindings.restart == uint32_t(skip);
    T low = T(~T(0)), high = 0, below = 0, any = 0, last = 0, others = 0;
    for (uint32_t i = 0; i < draw.count; ++i) {
      T index;
      std::memcpy(&index, data + size_t(i) * sizeof(T), sizeof(T));
      if constexpr (Swap) index = ppc::swapped(index);
      const T counts = !restarts || index != skip ? T(~T(0)) : T(0);
      const T short_one = sizeof(T) == 2 && index == T(~T(0)) ? counts : T(0), other = T(counts & ~short_one);
      any |= counts; last |= short_one; others |= other;
      low = std::min(low, T(index | T(~counts))); high = std::max(high, T(index & counts)); below = std::max(below, T(index & other));
    }
    return {any != 0, last != 0, others != 0, int64_t(low), int64_t(high), int64_t(below)};
  }
  void targets() {
    bool any = false;
    for (unsigned i = 0; i < bindings.color.size(); ++i) {
      const auto& t = bindings.color[i];
      if (!t.address) continue;
      any = true;
      const uint32_t bits = surface::bits((t.info >> 2) & 63);
      const uint64_t pixels = uint64_t(1 + ((t.size >> 10) & 0xFFFFF)) * 64;
      if (!mapped(t.address, pixels * bits / 8)) problem(DrawIssue::ColorTarget, 0, i);
    }
    if (!any && !(bindings.depth.address && (bindings.depth_control & 3))) problem(DrawIssue::ColorTarget);
    if (bindings.depth_control & 7) {
      const auto& d = bindings.depth;
      constexpr uint8_t bytes[] = {0, 2, 0, 4, 0, 4, 4, 8};
      const uint64_t pixels = uint64_t(1 + ((d.size >> 10) & 0xFFFFF)) * 64;
      if (!mapped(d.address, pixels * bytes[d.info & 7])) problem(DrawIssue::DepthTarget);
    }
  }
  static bool texture(const std::array<uint32_t, 7>& t) {
    // Lower bound for the base image only. A sampler must also validate
    // the actual pitch, tile mode, slice and mip before any texel read.
    const uint32_t width = (t[0] >> 19) + 1, height = (t[1] & 8191) + 1, format = t[1] >> 26;
    const uint32_t block = surface::compressed(format) ? 4 : 1;
    const uint64_t columns = (width + block - 1) / block, rows = (height + block - 1) / block;
    return mapped(t[2], columns * rows * surface::bits(format) / 8);
  }
  void shader(unsigned k) {
    // GX2VertexShader, GX2PixelShader and GX2GeometryShader have distinct
    // register prefixes. Program bytes may be in the embedded GX2RBuffer.
    struct Layout { uint32_t size, code, mode, resource; DrawIssue fault; };
    static constexpr Layout layouts[] = {
        {0x134, 0xD0, 0xD8, 0x124, DrawIssue::VertexShader},
        {0xE8, 0xA4, 0xAC, 0xD8, DrawIssue::PixelShader},
        {0xB0, 0x4C, 0x5C, 0xA0, DrawIssue::GeometryShader}};
    const auto l = layouts[k];
    const auto& stage = bindings.stages[k];
    auto& s = draw.shaders[k];
    s.descriptor = stage.descriptor;
    if (!mapped(s.descriptor, l.size)) return problem(l.fault, k);
    const auto* d = ppc::span(s.descriptor, l.size, false);
    s.program = {word(d + l.code + 4), word(d + l.code), 0};
    s.mode = word(d + l.mode);
    s.block_count = word(d + l.mode + 4); s.blocks = word(d + l.mode + 8);
    s.sampler_count = word(d + l.mode + 36); s.samplers = word(d + l.mode + 40);
    if (!s.program.address) {
      s.program.address = word(d + l.resource + 12);
      // Some GX2R descriptors specify only the element size and count.
      // GX2R buffer lengths are 32-bit even when the shader has its own length.
      const uint64_t capacity = uint64_t(word(d + l.resource + 4)) * word(d + l.resource + 8);
      if (capacity > UINT32_MAX || capacity < s.program.bytes) problem(l.fault, k);
      else if (!s.program.bytes) s.program.bytes = uint32_t(capacity);
    }
    if (!mapped(s.program.address, s.program.bytes) || s.program.bytes % 8) problem(l.fault, k);
    if (k == 2) {
      s.copy_program = {word(d + 0x58), word(d + 0x54), 0};
      if (!mapped(s.copy_program.address, s.copy_program.bytes) || s.copy_program.bytes % 8) problem(l.fault, k);
    }
    if (s.block_count > slots || s.sampler_count > sampler_slots ||
        (s.block_count && !mapped(s.blocks, s.block_count * 12)) ||
        (s.sampler_count && !mapped(s.samplers, s.sampler_count * 12))) return problem(DrawIssue::Reflection, k);
    for (uint32_t i = 0; i < s.block_count; ++i) {
      const auto* b = ppc::span(s.blocks + i * 12, 12, false);
      const auto slot = word(b + 4), size = word(b + 8);
      if (slot >= slots || !size) { problem(DrawIssue::UniformBlock, k, slot); continue; }
      auto& bound = bindings.stages[k].blocks[slot];
      if (!mapped(bound.address, bound.bytes)) bound = {};
      if (bound.bytes < size) { problem(DrawIssue::UniformBlock, k, slot, false); draw.lacks_block = true; }
    }
    for (uint32_t i = 0; i < s.sampler_count; ++i) {
      const uint32_t slot = word(ppc::span(s.samplers + i * 12 + 8, 4, false));
      if (slot >= sampler_slots || !texture(stage.textures[slot])) problem(DrawIssue::Texture, k, slot);
      else if (!stage.sampler_set[slot]) problem(DrawIssue::Sampler, k, slot);
    }
  }
  void fetch() {
    const uint32_t n = bindings.elements;
    if (!n || n > draw.inputs.size()) return problem(DrawIssue::FetchProgram);
    const uint32_t header = (((n + 15) / 16 + 1) * 8 + 15) & ~15u;
    if (!mapped(bindings.fetch, header + n * 16)) return problem(DrawIssue::FetchProgram);
    const auto* start = ppc::span(bindings.fetch + header, n * 16, false);
    constexpr uint8_t widths[] = {1,1,2,2,2,4,4,4,4,4,4,4,8,8,8,8,12,12,16,16};
    for (uint32_t i = 0; i < n; ++i) {
      const auto* p = start + 16 * i;
      const uint32_t a = word(p), format = word(p + 8), divisor = a >> 8 & 255;
      auto& in = draw.inputs[i];
      in = {a >> 16, a & 255, word(p + 4), format & 65535, word(p + 12), format >> 28 & 3, 0, 0};
      if (in.slot >= slots || in.location >= 32 || divisor > 2 || (divisor && !(format >> 31)))
        return problem(DrawIssue::FetchProgram, 0, in.slot);
      if (format >> 31) {
        in.divisor = divisor ? bindings.divisor[divisor - 1] : 1;
        if (!in.divisor) return problem(DrawIssue::FetchProgram, 0, in.slot);
      }
      const unsigned type = format & 255;
      if (type >= sizeof widths) return problem(DrawIssue::FetchFormat, 0, in.slot);
      in.bytes = widths[type];
      auto& buffer = bindings.buffers[in.slot];
      if (!mapped(buffer.address, buffer.bytes)) {
        problem(DrawIssue::AttributeBuffer, 0, in.slot, false);
        buffer.address = buffer.bytes = 0; draw.lacks_buffer = true;
      }
    }
    auto past = [&](const Attribute& in, uint32_t vertex) {
      const auto& buffer = bindings.buffers[in.slot];
      const uint32_t last = in.divisor && draw.instances ? (draw.instances - 1) / in.divisor : vertex;
      const uint64_t end = uint64_t(last) * buffer.stride + in.offset + in.bytes;
      return end > buffer.bytes ? end - buffer.bytes : 0;
    };
    if (short_index_ && std::any_of(draw.inputs.begin(), draw.inputs.begin() + n, [&](const Attribute& in) { return !in.divisor && past(in, 0xFFFF + draw.first); })) {
      draw.short_restart = true; draw.max_vertex = without_;
    }
    for (uint32_t i = 0; i < n; ++i) if (past(draw.inputs[i], draw.max_vertex)) { problem(DrawIssue::AttributeRange, 0, draw.inputs[i].slot); draw.past_end = true; }
  }
  void inputs() {
    const auto* d = draw.shaders[0].descriptor ? ppc::span(draw.shaders[0].descriptor, 0x134, false) : nullptr;
    if (!d || !runs(true)) return;
    for (uint32_t k = 0, n = std::min(word(d + 0x40), 32u); k < n; ++k) {
      const uint32_t location = word(d + 0x44 + 4 * k) & 255;
      draw.unbound |= location != 255 && std::none_of(draw.inputs.begin(), draw.inputs.end(), [&](const Attribute& in) { return in.bytes && in.location == location; });
    }
  }
};
}  // namespace gfx
