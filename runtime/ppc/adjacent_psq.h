// SPDX-License-Identifier: GPL-2.0-or-later
// Opt-in generated units only. No writes between the original instructions
// can be observed in ordinary main RAM, and neither instruction polls.
#pragma once
#include "paired_store.h"

namespace ppc {
#ifdef S4_COUNT_ADJACENT_PSQ
// Diagnostic per-host-thread counters only. Leave disabled for timing.
struct AdjacentPSQCounts { uint64_t fast, fallback; };
inline thread_local AdjacentPSQCounts adjacent_psq_counts{};
inline thread_local AdjacentPSQCounts adjacent_psq_load_counts{};
#endif

template<bool Descending>
S4_HOT void adjacent_psq_loads(Context& c, uint8_t* m, uint32_t low,
                               uint32_t first, uint32_t second) {
  const uint32_t a = Descending ? low + 8u : low;
  const uint32_t b = Descending ? low : low + 8u;
  // Load type lives in the upper half of GQR, independently of store type.
  if ((c.gqr[0] & 0x70000u) || low > RAM_SIZE - 16u) {
#ifdef S4_COUNT_ADJACENT_PSQ
    ++adjacent_psq_load_counts.fallback;
#endif
    // A fault in either lane leaves that instruction's destination unchanged.
    // A completed first load remains visible even if the registers alias.
    psq_load(c, m, a, first, 0, 0);
    psq_load(c, m, b, second, 0, 0);
    return;
  }
#ifdef S4_COUNT_ADJACENT_PSQ
  ++adjacent_psq_load_counts.fast;
#endif
  const auto read = [&](uint32_t ea, uint32_t reg) {
    uint32_t words[2];
    std::memcpy(words, m + ea, sizeof words);
    const double left = from_single(swapped(words[0]));
    const double right = from_single(swapped(words[1]));
    c.f[reg].ps0 = left;
    c.f[reg].ps1 = right;
  };
  read(a, first);
  read(b, second);
}

template<bool Descending>
S4_HOT void adjacent_psq_stores(Context& c, uint8_t* m, uint32_t low,
                                uint32_t first, uint32_t second) {
  // 'low' is the EA of the lesser signed displacement. In case of
  // wraparound the upper EA wraps too, and we take the scalar path.
  const uint32_t a = Descending ? low + 8u : low;
  const uint32_t b = Descending ? low : low + 8u;
  if ((c.gqr[0] & 7u) || low > RAM_SIZE - 16u) {
#ifdef S4_COUNT_ADJACENT_PSQ
    ++adjacent_psq_counts.fallback;
#endif
    // Preserve quantization, mapped writes and partial faults in guest order.
    psq_store(c, m, a, first, 0, 0);
    psq_store(c, m, b, second, 0, 0);
    return;
  }
#ifdef S4_COUNT_ADJACENT_PSQ
  ++adjacent_psq_counts.fast;
#endif
  const auto write = [&](uint32_t ea, uint32_t reg) {
    const uint32_t words[] = {swapped(detail::flushed_single(c.f[reg].ps0)),
                              swapped(detail::flushed_single(c.f[reg].ps1))};
    std::memcpy(m + ea, words, sizeof words);
  };
  write(a, first);
  write(b, second);
  // A contiguous 16-byte span touches at most two checkpoint pages.
  g_dirty[low >> PAGE_SHIFT] = g_dirty[(low + 15u) >> PAGE_SHIFT] = 1;
}
}  // namespace ppc
