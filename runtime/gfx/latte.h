// Bounded inspection of Latte's little-endian control flow and clauses.
// Descriptors are PowerPC byte order. Instruction bytes are GPU byte order.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "draw_packet.h"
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
