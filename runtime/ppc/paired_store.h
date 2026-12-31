// SPDX-License-Identifier: GPL-2.0-or-later
// Internal to the two paired-store implementations. No generated-code changes.
#pragma once
#include "ppc.h"

namespace ppc::detail {
// Same encoding as to_single(d, true). The paired store always flushes
// tiny inputs to signed zero, so zero needs no exception and there is no
// gradual-underflow path. Keep both lanes as integer bits, including NaNs.
inline uint32_t flushed_single(double d) {
  const uint64_t x = bits(d);
  const uint32_t hi = uint32_t(x >> 32);
  const uint32_t lane = (hi & 0xC0000000u) | (uint32_t(x >> 29) & 0x3FFFFFFFu);
  return (hi & 0x7FF00000u) > (896u << 20) ? lane : hi & 0x80000000u;
}

// Call only for unquantized two-lane stores wholly inside contiguous RAM.
inline void store_ram_pair(const Context& c, uint8_t* m, uint32_t ea, uint32_t rs) {
  // Both words are in RAM. Snapshot both lanes before writing. Only the
  // endpoints of the eight-byte span can touch distinct checkpoint pages.
  const auto a = swapped(flushed_single(c.f[rs].ps0));
  const auto b = swapped(flushed_single(c.f[rs].ps1));
  std::memcpy(m + ea, &a, sizeof a);
  std::memcpy(m + ea + 4, &b, sizeof b);
  g_dirty[ea >> PAGE_SHIFT] = g_dirty[(ea + 7) >> PAGE_SHIFT] = 1;
}
} // namespace ppc::detail
