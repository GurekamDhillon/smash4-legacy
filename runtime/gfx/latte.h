// Bounded inspection of Latte's little-endian control flow and clauses.
// Descriptors are PowerPC byte order. Instruction bytes are GPU byte order.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "latte_sampler.h"
#include "primitives.h"
#include <bit>
#include <span>

namespace gfx::latte {
struct Pair {
  uint32_t a, b;
  uint32_t cf() const { return (b >> 23) & 127; }
  bool alu() const { return b & (1u << 29); }
  uint32_t alu_type() const { return (b >> 26) & 15; }
  uint32_t clause() const { return alu() ? a & 0x3FFFFF : a; }
  uint32_t units() const { return alu() ? ((b >> 18) & 127) + 1 : (((b >> 10) & 7) + ((b >> 16) & 8) + 1) * 2; }
  bool end() const { return !alu() && (b & (1u << 21)); }
  uint32_t op3() const { return (b >> 15) & 7 ? (b >> 13) & 31 : 0; }
  uint32_t op2() const { return (b >> 7) & 2047; }
  bool last() const { return a >> 31; }
  unsigned literals() const {
    unsigned words = 0;
    for (uint32_t s : {a, a >> 13, op3() ? b : 0})
      if ((s & 511) == 253) words = std::max(words, ((s >> 10) & 3) + 1);
    return (words + 1) / 2;
  }
};
struct Program {
  std::span<const uint8_t> bytes;
  explicit Program(const DrawPacket::Buffer& code) {
    if (code.address && code.bytes && code.bytes % 8 == 0 && code.bytes <= 1024 * 1024)
      if (auto* p = ppc::span(code.address, code.bytes, false)) bytes = {p, code.bytes};
  }
  size_t size() const { return bytes.size() / 8; }
  Pair read(size_t i) const {
    if (i >= size()) return {};
    Pair p;
    static_assert(sizeof p == 8);
    std::memcpy(&p, bytes.data() + i * 8, 8);
    if constexpr (std::endian::native != std::endian::little) {
      p.a = ppc::swapped(p.a);
      p.b = ppc::swapped(p.b);
    }
    return p;
  }
  bool contains(Pair p) const { return p.clause() <= size() && p.units() <= size() - p.clause(); }
};

// One instruction of a texture clause. Fields as in the R600 instruction set, TEX_DWORD0 to 2.
struct TextureOp {
  enum { LOAD = 3, SIZE = 4, SLOPES_ACROSS = 7, SLOPES_DOWN = 8, SET_ACROSS = 11, SET_DOWN = 12, FOUR = 15, SAMPLE = 16 };
  // How a sample gets its level: from its size on the screen, the level itself, that size with something added, the
  // first level, or slopes that SET_ACROSS and SET_DOWN gave.
  enum How { SCREEN, LEVEL, ADDED, FIRST, SLOPES };
  unsigned opcode, image, sampler, from, to;
  uint32_t order, select;                        // which parts go where, and where the coordinates come from
  bool compared = false, in_texels = false;      // in_texels: coordinates from 0 to the size instead of 0 to 1
  bool third_in_texels = false;                  // the same for the third one
  How how = SCREEN;
  float added = 0;                               // to the level
  std::array<int, 2> moved{};                    // half texels
  const char* fault = nullptr;
  TextureOp(Pair op, uint32_t last)
      : opcode(op.a & 31), image(op.a >> 8 & 255), sampler(last >> 15 & 31), from(op.a >> 16 & 127), to(op.b & 127), order(op.b >> 9), select(last) {
    const bool known = opcode == LOAD || opcode == SIZE || opcode == SLOPES_ACROSS || opcode == SLOPES_DOWN || opcode == SET_ACROSS || opcode == SET_DOWN;
    if (!known && (opcode < FOUR || opcode > 27 || (opcode > 20 && opcode < 24))) { fault = name(opcode); return; }
    if ((op.a & 0x1800000) || (op.b & 128)) { fault = "texture instruction with an address register"; return; }
    if (op.a & 32) { fault = "texture instruction that returns fractions"; return; }
    for (unsigned k = 0; k < 2; ++k) moved[k] = int32_t(last << (27 - 5 * k)) >> 27;
    if (opcode == LOAD && ((moved[0] | moved[1]) & 1 || last >> 10 & 31)) { fault = "texel offset that is not whole"; return; }
    if (known) return;
    compared = opcode >= 24;
    how = opcode == 20 ? SLOPES : opcode == FOUR ? FIRST : How(opcode & 3);
    added = float(int32_t(op.b << 4) >> 25) / 16;
    const uint32_t kind = op.b >> 28 & 3;
    if (kind != 0 && kind != 3) { fault = "texture coordinates of two kinds"; return; }
    in_texels = !kind; third_in_texels = !(op.b >> 30 & 1);
    if (last >> 10 & 31) fault = "texture offset between slices";
  }
  uint32_t part(unsigned k) const { return select >> (20 + 3 * k) & 7; }
  // What a texture of this kind cannot do with it, or null
  const char* against(Sampler::Kind kind, bool line) const {
    if (opcode == FOUR && (line || kind == Sampler::CUBE || kind == Sampler::VOLUME)) return line ? "four texels of a texture with one row" : kind == Sampler::CUBE ? "four texels of a cube" : "four texels in three dimensions";
    if (opcode == LOAD || opcode == SIZE) return kind == Sampler::CUBE ? "texels or size of a cube" : nullptr;
    if (kind == Sampler::CUBE && (in_texels || moved[0] || moved[1] || how == SLOPES)) return "cube texture with an offset or slopes";
    if (kind == Sampler::STACK && !third_in_texels) return "slice chosen by a fraction";
    if (kind == Sampler::VOLUME && third_in_texels != in_texels) return "texture coordinates of two kinds";
    if (kind == Sampler::VOLUME && compared) return "depth comparison in three dimensions";
    return compared && how == ADDED ? "depth comparison with a level offset" : nullptr;
  }

private:
  // The text outlives every shader.
  static const char* name(unsigned opcode) {
    using Text = std::array<char, 36>;
    static const auto names = [] {
      std::array<Text, 32> t{};
      for (unsigned i = 0; i < 32; ++i) std::snprintf(t[i].data(), t[i].size(), "unsupported texture instruction %u", i);
      return t;
    }();
    return names[opcode & 31].data();
  }
};

// Exports besides a position, parameters and colors.
// The second to fourth position of a vertex: PA_CL_VS_OUT_CNTL says what the chip does with them. Without distances to cut
// by, a layer or another viewport it is only the size of a point. Null: nothing for triangles.
inline const char* more_positions(const DrawPacket& packet) {
  const auto* d = ppc::span(packet.bindings.stages[0].descriptor, 0x134, false);
  uint32_t control;
  if (!d) return "unmapped vertex shader descriptor";
  std::memcpy(&control, d + 0x38, 4);
  control = ppc::swapped(control);
  return control & 0xFFFF ? "clip or cull distances" : control & 0x1E0000 ? "a vertex that chooses its layer, viewport or edges" : nullptr;
}
// DB_SHADER_CONTROL: a pixel's own depth, in the red of export 61. fault: it changes more than that.
inline bool sets_depth(const DrawPacket& packet, const char*& fault) {
  const auto* d = ppc::span(packet.bindings.stages[1].descriptor, 0xE8, false);
  uint32_t control = 0;
  if (d) std::memcpy(&control, d + 0x9C, 4);
  control = ppc::swapped(control);
  fault = control & 0x102 ? "a pixel that sets its stencil or coverage" : nullptr;
  return control & 1;
}

// A loop that counts takes its turns from a constant that comes with the shader (GX2LoopVar: where among the stage's 32
// constants, in bytes, and the value). SQ_LOOP_CONST: turns, first index and what a turn adds to the index.
struct LoopConstant {
  static constexpr uint32_t most = 4096;         // turns of all the loops around each other, multiplied
  uint32_t turns = 0, first = 0, step = 0;
  const char* fault = "loop constant that the shader does not give";
  LoopConstant(const DrawPacket& packet, unsigned stage, Pair p) {
    const auto* d = ppc::span(packet.bindings.stages[stage].descriptor, stage ? 0xE8 : 0x134, false);
    if (!d) { fault = "invalid shader descriptor"; return; }
    auto word = [](const uint8_t* at) { uint32_t v; std::memcpy(&v, at, 4); return ppc::swapped(v); };
    const uint32_t at = stage ? 0xC8 : 0xF4, count = word(d + at), wanted = p.b >> 3 & 31;
    if (!count) return;
    const auto* all = count > 32 ? nullptr : ppc::span(word(d + at + 4), count * 8, false);
    if (!all) { fault = "invalid loop constants"; return; }
    for (uint32_t i = 0; i < count; ++i) if (word(all + i * 8) == wanted * 4) {
      const uint32_t v = word(all + i * 8 + 4);
      turns = v & 4095; first = v >> 12 & 4095; step = v >> 24; fault = nullptr;
    }
  }
  // Whether the chip takes the highest bits as a sign is not written anywhere, so an index with one is refused.
  const char* index_fault() const { return first >> 11 || step >> 7 ? "loop index that may be negative" : nullptr; }
};

// What a pixel program does for certain, without running it.
struct PixelEnd {
  bool drops = true;                             // it may drop a pixel, or there is something in it that is not known here
  unsigned colors = 0;                           // exported outside of every branch
  explicit PixelEnd(const Program& code) {
    bool may_drop = false;
    int inside = 0;
    for (size_t pc = 0; pc < code.size() && pc < 1024; ++pc) {
      const auto p = code.read(pc);
      if (p.alu()) {
        const auto type = p.alu_type();
        if (!code.contains(p) || (type != 8 && type != 9 && type != 10 && type != 11 && type != 15)) return;
        inside += type == 9 ? 1 : type == 10 ? -1 : type == 11 ? -2 : 0;
        for (uint32_t i = p.clause(), end = p.clause() + p.units(); i < end;) {
          unsigned literals = 0;
          for (;;) {
            if (i == end) return;
            const auto slot = code.read(i++);
            const uint32_t op = slot.op3() ? 0 : slot.op2();
            may_drop |= (op >= 44 && op <= 47) || op == 64 || op == 65 || (op >= 70 && op <= 73);
            literals = std::max(literals, slot.literals());
            if (slot.last()) break;
          }
          i += literals;
        }
        continue;
      }
      switch (p.cf()) {
        case 0: case 1: case 2: case 3: case 10: case 13: break;
        case 11: ++inside; break;
        case 14: inside -= int(p.b & 7); break;
        case 39: case 40:
          if (!inside && !(p.a >> 13 & 3) && !(p.a & 1u << 22)) for (unsigned i = 0, n = (p.b >> 17 & 15) + 1, base = p.a & 8191; i < n && base + i < 8; ++i) colors |= 1u << (base + i);
          break;
        default: return;                         // loops, for example
      }
      if (p.end()) { drops = may_drop || inside != 0; return; }
    }
  }
};

// A linear census, not an execution trace. Branches are counted, never followed.
struct Opcodes {
  std::bitset<128> cf;
  std::bitset<16> alu;
  std::bitset<2048> op2;
  std::bitset<32> op3, tex;
  bool scan(const Program& code) {
    for (size_t pc = 0; pc < code.size() && pc < 1024; ++pc) {
      const auto p = code.read(pc);
      if (p.alu()) {
        alu.set(p.alu_type());
        if (!code.contains(p)) return false;
        const uint32_t end = p.clause() + p.units();
        for (uint32_t i = p.clause(); i < end;) {
          unsigned literals = 0, group = 0;
          for (;;) {
            if (++group > 5 || i == end) return false;
            const auto slot = code.read(i++);
            if (slot.op3()) op3.set(slot.op3());
            else op2.set(slot.op2());
            literals = std::max(literals, slot.literals());
            if (slot.last()) break;
          }
          if (literals > end - i) return false;
          i += literals;
        }
      } else {
        cf.set(p.cf());
        if (p.cf() == 1) {
          if (!code.contains(p)) return false;
          for (uint32_t i = 0; i < p.units(); i += 2) tex.set(code.read(p.a + i).a & 31);
        }
        if (p.end()) return true;
      }
    }
    return false;
  }
};
}  // namespace gfx::latte
