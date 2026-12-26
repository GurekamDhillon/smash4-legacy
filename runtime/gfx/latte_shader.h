// Small, fail-closed interpreter for straight-line Latte programs.
// It only reads guest memory. Missing inputs are tracked per component.
// Opcode numbers: r600_opcodes_def.inl in https://gist.github.com/exjam/d4b596605f56ea1bc075
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "latte.h"
#include "latte_sampler.h"
#include <cmath>
#include <cstdio>
#include <limits>

namespace gfx::latte {
using Vec = std::array<float, 4>;
constexpr float missing = std::numeric_limits<float>::quiet_NaN();
constexpr Vec unbound{missing, missing, missing, missing};
inline float select(const Vec& v, unsigned channel) {
  if (channel <= 3) return v[channel];
  return channel == 4 ? 0.f : channel == 5 ? 1.f : missing;
}
inline uint32_t guest(const uint8_t* data) {
  uint32_t value;
  std::memcpy(&value, data, 4);
  return ppc::swapped(value);
}

// Names the operation, so a report says what to write next. The text outlives every shader.
inline const char* unsupported(bool three, unsigned op) {
  using Text = std::array<char, 28>;
  static const auto names = [] {
    std::array<std::array<Text, 128>, 2> t{};
    for (unsigned k = 0; k < 2; ++k) for (unsigned i = 0; i < 128; ++i)
      std::snprintf(t[k][i].data(), t[k][i].size(), "unsupported OP%u %u", k + 2, i);
    return t;
  }();
  return op < 128 ? names[three][op].data() : "unsupported ALU operation";
}

struct Output {
  Vec position = unbound;
  std::array<Vec, 8> parameters;
  Vec color = unbound;
  Output() { parameters.fill(unbound); }
};

class Shader {
public:
  Shader(const DrawPacket& p, unsigned stage)
      : packet_(p), stage_(stage), resources_(p.bindings.stages[stage < 2 ? stage : 0]),
        program_(p.draw.shaders[stage < 2 ? stage : 0].program) {}
  const char* fault = nullptr;
  Sampler::Targets render_targets{};
  bool allow_sampling = true;
  uint32_t instruction = 0;
  bool vertex(uint32_t id, uint32_t instance, Output& out) {
    live_.reset(); fault = nullptr; out = Output{};
    if (stage_ || id > packet_.draw.max_vertex || instance >= packet_.draw.instances)
      return fail("vertex or instance index outside draw");
    id_ = id;
    instance_ = instance;
    if (!run(out)) return false;
    for (float v : out.position) if (!std::isfinite(v)) return fail("missing position export");
    return true;
  }
  // True with killed set: the shader dropped this pixel and there is no color.
  bool killed = false;
  bool pixel(const std::array<Vec, 8>& inputs, Vec& color) {
    if (stage_ != 1) return fail("wrong pixel shader stage");
    Output out;
    live_.reset(); fault = nullptr; killed = false;
    for (unsigned i = 0; i < inputs.size(); ++i) reg(i) = inputs[i];
    if (!run(out)) return false;
    if (killed) return true;
    for (float v : out.color) if (!std::isfinite(v)) return fail("missing pixel export");
    color = out.color;
    return true;
  }

private:
  const DrawPacket& packet_;
  unsigned stage_;
  const DrawPacket::Stage& resources_;
  Program program_;
  uint32_t id_ = 0, instance_ = 0;
  // Avoid clearing 128 vector registers for each fragment. Initialize
  // registers lazily so reads of absent components can fail explicitly.
  std::array<Vec, 128> regs_;
  std::bitset<128> live_;
  Vec previous_ = unbound;
  float previous_scalar_ = missing;
  std::array<Sampler, DrawPacket::sampler_slots> samplers_;
  Vec& reg(unsigned i) {
    if (!live_[i]) { live_.set(i); regs_[i] = unbound; }
    return regs_[i];
  }
  bool fail(const char* message) {
    if (!fault) fault = message;
    return false;
  }
  bool fetch() {
    const auto* d = ppc::span(resources_.descriptor, 0x134, false);
    if (!d) return fail("unmapped vertex shader descriptor");
    const unsigned n = guest(d + 0x40);
    if (!n || n > 32) return fail("unsupported vertex semantic count");
    for (unsigned semantic = 0; semantic < n; ++semantic) {
      const uint32_t location = guest(d + 0x44 + 4 * semantic) & 255;
      if (location == 255) continue;
      const DrawPacket::Attribute* src = nullptr;
      for (const auto& in : packet_.draw.inputs) {
        if (in.bytes && in.location == location) {
          if (src) return fail("ambiguous vertex semantic");
          src = &in;
        }
      }
      if (!src || src->slot >= DrawPacket::slots) return fail("unbound vertex semantic");
      const auto& buf = packet_.bindings.buffers[src->slot];
      const uint32_t element = src->divisor ? instance_ / src->divisor : id_;
      const uint64_t offset = uint64_t(element) * buf.stride + src->offset;
      if (offset + src->bytes > buf.bytes || offset + buf.address > UINT32_MAX)
        return fail("attribute outside vertex buffer");
      const auto* ptr = ppc::span(buf.address + (uint32_t)offset, src->bytes, false);
      if (!ptr) return fail("unmapped vertex element");
      Vec raw = unbound;
      switch (src->format) {
        case 0x806: case 0x80D: case 0x811: case 0x813:
          if (src->endian == 1 || src->bytes > 16) return fail("unsupported float byte order");
          for (unsigned k = 0; k < src->bytes / 4; ++k) {
            uint32_t word = guest(ptr + k * 4);
            if (!src->endian) word = ppc::swapped(word);
            raw[k] = std::bit_cast<float>(word);
          }
          break;
        case 0x803: case 0x808: case 0x80F: {
          if (src->endian == 2 || src->bytes > 8) return fail("unsupported half byte order");
          for (unsigned k = 0; k < src->bytes / 2; ++k) {
            const auto* h = ptr + k * 2;
            const unsigned bits = src->endian ? (h[0] << 8) | h[1] : (h[1] << 8) | h[0];
            const unsigned exponent = (bits >> 10) & 31, mantissa = bits & 1023;
            if (exponent == 31) return fail("nonfinite half input");
            const float value = exponent ? std::ldexp(float(mantissa + 1024), int(exponent) - 25)
                                         : std::ldexp(float(mantissa), -24);
            raw[k] = (bits & 32768) ? -value : value;
          }
          break;
        }
        case 0: case 4: case 10: {
          const unsigned flip = src->endian == 1 ? 1 : src->endian == 2 ? 3 : 0;
          if (flip >= src->bytes || src->bytes > 4) return fail("unsupported normalized byte order");
          for (unsigned k = 0; k < src->bytes; ++k) raw[k] = ptr[k ^ flip] / 255.f;
          break;
        }
        default: return fail("unsupported vertex input format");
      }
      for (unsigned k = 0; k < 4; ++k)
        reg(semantic + 1)[k] = select(raw, (src->channels >> (24 - k * 8)) & 7);
    }
    return true;
  }
  float operand(Pair clause, uint32_t input, bool absolute, unsigned literal, unsigned end) {
    const unsigned src = input & 511, component = (input >> 10) & 3;
    if (input & 512) return missing; // relative addressing
    float value = missing;
    if (src < 128) value = reg(src)[component];
    else if (src < 192) {
      const bool bank = src >= 160;
      const unsigned block = (clause.a >> (bank ? 26 : 22)) & 15;
      const unsigned mode = bank ? clause.b & 3 : clause.a >> 30;
      const unsigned start = (clause.b >> (bank ? 10 : 2)) & 255;
      if (!mode || mode == 3 || (src & 31) >= mode * 16) return missing;
      const auto& buf = resources_.blocks[block];
      const unsigned offset = (start * 16 + (src & 31)) * 16 + component * 4;
      if (offset + 4 > buf.bytes || offset > UINT32_MAX - buf.address) return missing;
      const auto* bytes = ppc::span(buf.address + offset, 4, false);
      // Uniform blocks contain little-endian GPU words. Explicit register
      // writes, below, already hold numeric values from the command sink.
      if (bytes) value = std::bit_cast<float>(ppc::swapped(guest(bytes)));
    } else if (src >= 256) {
      const unsigned index = (src - 256) * 4 + component;
      if (resources_.register_set[index]) value = std::bit_cast<float>(resources_.registers[index]);
    } else if (src == 248) value = 0;
    else if (src == 249) value = 1;
    else if (src == 252) value = 0.5f;
    else if (src == 253 && literal + component / 2 < end) {
      auto pair = program_.read(literal + component / 2);
      value = std::bit_cast<float>(component & 1 ? pair.b : pair.a);
    } else if (src == 254) value = previous_[component];
    else if (src == 255) value = previous_scalar_;
    if (absolute) value = std::abs(value);
    if (input & 4096) value = -value;
    return value;
  }
  // Operations only the fifth, scalar unit has.
  static bool scalar_only(Pair p) { return !p.op3() && p.op2() >= 96 && p.op2() < 128; }
  static bool one_input(unsigned op2) { return op2 == 25 || (op2 >= 16 && op2 <= 20) || (op2 >= 97 && op2 <= 106); }
  static float limited(float v, float at_infinity) { return std::isinf(v) ? std::copysign(at_infinity, v) : v; }
  bool alu(Pair clause) {
    if (clause.alu_type() != 8 || (clause.b & (1u << 25)) || !program_.contains(clause))
      return fail("unsupported or truncated ALU clause");
    previous_ = unbound; previous_scalar_ = missing;
    const unsigned end = clause.clause() + clause.units();
    for (unsigned i = clause.clause(); i < end;) {
      std::array<Pair, 5> ops;
      std::array<unsigned, 5> unit{};
      unsigned count = 0, literals = 0;
      for (;;) {
        if (i == end || count == ops.size()) return fail("unterminated ALU group");
        const auto p = ops[count++] = program_.read(i++);
        literals = std::max(literals, p.literals());
        if (p.last()) break;
      }
      if (literals > end - i) return fail("truncated ALU literals");
      // Units 0 to 3 are x, y, z, w. Unit 4 is the scalar one: it takes its own operations, and a second
      // operation for a component whose unit is taken.
      std::array<float, 5> result;
      result.fill(missing);
      unsigned used = 0, reduce = 0, reduction = 0;
      // All operations in a VLIW group read the old register file.
      for (unsigned j = 0; j < count; ++j) {
        const auto p = ops[j];
        const unsigned lane = (p.b >> 29) & 3, op = p.op3() ? p.op3() : p.op2();
        if ((p.a & (3u << 29)) || (p.b & (1u << 28)) || (!p.op3() && (p.b & 12)))
          return fail("conditional or relative ALU write");
        if (!p.op3() && op == 26) continue;
        unit[j] = scalar_only(p) || (used >> lane & 1) ? 4 : lane;
        if (used >> unit[j] & 1) return fail("two operations for one ALU unit");
        used |= 1u << unit[j];
        const float a = operand(clause, p.a, !p.op3() && (p.b & 1), i, end);
        const float b = !p.op3() && one_input(op) ? 0.f : operand(clause, p.a >> 13, !p.op3() && (p.b & 2), i, end);
        if (!std::isfinite(a) || !std::isfinite(b)) return fail("invalid ALU input or unbound uniform");
        constexpr float most = std::numeric_limits<float>::max();
        float& value = result[unit[j]];
        if (p.op3()) {
          const float c = operand(clause, p.b, false, i, end);
          constexpr float after[] = {1, 2, 4, 0.5f};
          switch (op) {
            case 16: case 17: case 18: case 19: case 20: case 21: case 22: case 23: value = (a * b + c) * after[op & 3]; break;
            case 24: value = a == 0 ? b : c; break;
            case 25: value = a > 0 ? b : c; break;
            case 26: value = a >= 0 ? b : c; break;
            default: return fail(unsupported(true, op));
          }
        } else switch (op) {
          case 0: value = a + b; break;
          case 1: case 2: value = a * b; break;
          case 3: case 5: value = std::max(a, b); break;
          case 4: case 6: value = std::min(a, b); break;
          case 8: value = a == b; break;
          case 9: value = a > b; break;
          case 10: value = a >= b; break;
          case 11: value = a != b; break;
          case 16: value = a - std::floor(a); break;
          case 17: value = std::trunc(a); break;
          case 18: value = std::ceil(a); break;
          case 19: value = std::nearbyint(a); break;
          case 20: value = std::floor(a); break;
          case 25: value = a; break;
          case 44: case 45: case 46: case 47:
            if (stage_ != 1) return fail("pixel kill outside a pixel shader");
            value = op == 44 ? a == b : op == 45 ? a > b : op == 46 ? a >= b : a != b;
            killed |= value != 0;
            break;
          case 80: case 81: case 83:
            if (unit[j] == 4 || (reduce && reduction != op)) return fail("mixed four-part ALU operation");
            value = op == 83 ? a : a * b; reduction = op; ++reduce; break;
          case 97: value = std::exp2(a); break;
          case 98: value = limited(std::log2(a), most); break;
          case 99: value = std::log2(a); break;
          case 100: value = limited(1 / a, most); break;
          case 101: value = limited(1 / a, 0); break;
          case 102: value = 1 / a; break;
          case 103: value = limited(1 / std::sqrt(a), most); break;
          case 104: value = limited(1 / std::sqrt(a), 0); break;
          case 105: value = 1 / std::sqrt(a); break;
          case 106: value = std::sqrt(a); break;
          default: return fail(unsupported(false, op));
        }
        if (!std::isfinite(value)) return fail("nonfinite ALU result");
      }
      if (reduce) {
        if (reduce != 4) return fail("incomplete four-part ALU operation");
        const float total = reduction == 83 ? std::max(std::max(result[0], result[1]), std::max(result[2], result[3]))
                                            : (result[0] + result[1]) + (result[2] + result[3]);
        std::fill_n(result.begin(), 4, total);
      }
      for (unsigned j = 0; j < count; ++j) {
        const auto p = ops[j];
        if (!p.op3() && p.op2() == 26) continue;
        float& value = result[unit[j]];
        constexpr float scale[] = {1, 2, 4, 0.5f};
        if (!p.op3()) value *= scale[(p.b >> 5) & 3];
        if (p.b >> 31) value = std::clamp(value, 0.f, 1.f);
        if (p.op3() || (p.b & 16)) reg((p.b >> 21) & 127)[(p.b >> 29) & 3] = value;
      }
      std::copy_n(result.begin(), 4, previous_.begin());
      previous_scalar_ = result[4];
      i += literals;
    }
    return true;
  }
  bool export_value(Pair p, Output& out) {
    if (p.a & (1u << 22)) return fail("relative export");
    const unsigned type = (p.a >> 13) & 3, base = p.a & 8191, source = (p.a >> 15) & 127;
    const unsigned burst = (p.b >> 17) & 15;
    for (unsigned i = 0; i <= burst; ++i) {
      Vec* dst = nullptr;
      if (!stage_ && type == 1 && base + i == 60) dst = &out.position;
      if (!stage_ && type == 2 && base + i < out.parameters.size()) dst = &out.parameters[base + i];
      if (stage_ && !type && base + i == 0) dst = &out.color;
      if (!dst || source + i >= 128) return fail("unsupported export target");
      for (unsigned k = 0; k < 4; ++k) {
        const unsigned channel = (p.b >> (k * 3)) & 7;
        if (channel != 7) (*dst)[k] = select(reg(source + i), channel);
      }
    }
    return true;
  }
  bool texture(Pair clause) {
    if (!allow_sampling) return fail("sampling disabled in isolated fragment probe");
    if (stage_ != 1 || !program_.contains(clause)) return fail("unsupported or truncated texture clause");
    for (unsigned i = 0; i < clause.units(); i += 2) {
      const auto op = program_.read(clause.a + i);
      const auto select_word = program_.read(clause.a + i + 1).a;
      const auto opcode = op.a & 31, image = (op.a >> 8) & 255, sampler = (select_word >> 15) & 31;
      if ((opcode != 16 && opcode != 19) || (op.a & 0x1800020) || (op.b & 0xFE00080) ||
          ((op.b >> 28) & 3) != 3 || (select_word & 32767)) return fail("unsupported texture instruction");
      if (image >= samplers_.size() || !samplers_[image].prepare(resources_, image, sampler, render_targets))
        return fail("unsupported texture, sampler or render target dependency");
      const auto& src = reg((op.a >> 16) & 127);
      Vec rgba;
      if (!samplers_[image].sample(select(src, (select_word >> 20) & 7), select(src, (select_word >> 23) & 7), rgba))
        return fail("invalid texture coordinates");
      auto& dst = reg(op.b & 127);
      for (unsigned k = 0; k < 4; ++k) {
        const unsigned component = (op.b >> (9 + k * 3)) & 7;
        if (component != 7) dst[k] = select(rgba, component);
      }
    }
    return true;
  }
  bool run(Output& out) {
    const unsigned limit = (unsigned)std::min<size_t>(program_.size(), 256);
    for (instruction = 0; instruction < limit; ++instruction) {
      const auto p = program_.read(instruction);
      if (p.alu()) {
        if (!alu(p)) return false;
      } else {
        if (p.cf() < 32 && (p.b & (3u << 8))) return fail("conditional control flow");
        switch (p.cf()) {
          case 0: break;
          case 19:
            if (stage_) return fail("pixel shader fetch call");
            if (!fetch()) return false;
            break;
          case 39: case 40:
            if (!export_value(p, out)) return false;
            break;
          case 1: if (!texture(p)) return false; break;
          default: return fail("unsupported control flow");
        }
        if (p.end()) return true;
      }
    }
    return fail("unterminated or oversized program");
  }
};
}  // namespace gfx::latte
