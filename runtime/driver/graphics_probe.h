// Read-only GX2 diagnostics for incomplete-title boot probes. No image data leaves guest memory.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../gfx/commands.h"
#include "../gfx/scan.h"
#include "../ppc/ppc.h"
#include <cstdio>
#include <cstring>

namespace driver {
struct GraphicsProbe {
  using Count = unsigned long long;
  Count commands = 0, lists = 0, skipped = 0, draws = 0, indexed = 0, shaders = 0, textures = 0;
  Count swaps = 0, clears = 0, copies = 0, tv = 0, pad = 0, marks = 0, inspected = 0, varied = 0, nonzero = 0;
  uint32_t list_budget = 0, scan_budget = 0;
  void begin_frame() { list_budget = 4 * 1024 * 1024; scan_budget = 32 * 1024 * 1024; }

  // Check the raw source region, including horizontal padding. A varying byte pattern
  // might simply be stale memory. No count here means a picture was rendered.
  void screen(const uint32_t* w) {
    if (w[8] & 3) ++tv;
    if (w[8] & 12) ++pad;
    uint32_t direct[9];
    if (!w[0]) {
      ++marks;
      if (!os::active_scan(w[8], direct)) return;
      w = direct;
    }
    if (tv + pad <= 2) std::fprintf(stderr, "GX2 screen target %u, %ux%u pitch %u tile %u format %X\n",
                                   w[8], w[1], w[2], w[3], w[4], w[7]);
    if ((w[7] & 63) != 0x1A || !w[1] || !w[2] || w[1] > w[3] || w[3] > 4096 || w[2] > 2160 || w[6]) return;
    const uint32_t size = w[3] * w[2] * 4;
    if (size > scan_budget) return;
    scan_budget -= size;
    const auto* p = ppc::span(w[0], size, false);
    if (!p) return;
    ++inspected;
    const bool different = std::memcmp(p, p + 4, size - 4) != 0;
    if (different) ++varied;
    if (different || p[0] || p[1] || p[2] || p[3]) ++nonzero;
  }

  // Nested lists reside in guest byte order. Read only the operands needed here.
  // Bound recursion and total work even for cyclic or damaged lists.
  void list(uint32_t address, uint32_t size, unsigned depth) {
    ++lists;
    if (!size) return;
    if (!address || (size & 3) || size > list_budget || depth > 8) { ++skipped; return; }
    const auto* p = ppc::span(address, size, false);
    if (!p) { ++skipped; return; }
    list_budget -= size;
    auto read = [&](uint32_t at) { uint32_t v; std::memcpy(&v, p + at, 4); return ppc::swapped(v); };
    for (uint32_t at = 0; at < size; ) {
      const uint32_t head = read(at), n = head & 4095;
      at += 4;
      if ((head & 0xFF000000) != gfx::MARK || n * 4 > size - at) { ++skipped; return; }
      uint32_t args[9];
      const auto op = head >> 12 & 4095;
      if (op == gfx::CALL || op == gfx::TO_SCREEN)
        for (uint32_t i = 0; i < n && i < 9; ++i) args[i] = read(at + 4 * i);
      command(op, args, n, depth);
      at += n * 4;
    }
  }
  void command(uint32_t op, const uint32_t* w, uint32_t n, unsigned depth = 0) {
    if (op == gfx::PAD) return;
    ++commands;
    switch (op) {
      case gfx::CALL: if (n == 2) list(w[0], w[1], depth + 1); else ++skipped; break;
      case gfx::DRAW: ++draws; break;
      case gfx::DRAW_INDEXED: ++indexed; break;
      case gfx::TEXTURE: ++textures; break;
      case gfx::SHADER: ++shaders; break;
      case gfx::CLEAR_BOTH: case gfx::CLEAR_COLOR: ++clears; break;
      case gfx::COPY_SURFACE: case gfx::RESOLVE: ++copies; break;
      case gfx::TO_SCREEN: if (n == 9) screen(w); else ++skipped; break;
      case gfx::SWAP: ++swaps; break;
      default: break;
    }
  }
  void report(Count frames) const {
    std::fprintf(stderr, "GX2 after %llu frames: commands %llu lists %llu skipped %llu draws %llu indexed %llu "
                 "shaders %llu textures %llu color_clears %llu copies %llu swaps %llu TV %llu DRC %llu "
                 "marks %llu sources_checked %llu nonzero %llu varied %llu\n",
                 frames, commands, lists, skipped, draws, indexed, shaders, textures, clears, copies,
                 swaps, tv, pad, marks, inspected, nonzero, varied);
  }
};
}  // namespace driver
