// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ppc.h"

namespace ppc {
// Prefix for lwzu +4, addic. -1, stwbrx, bne. Only a contiguous
// locked-cache range has both plain byte semantics and idempotent
// per-page marks. Leave the final word and each poll to the scalar loop.
// That iteration overwrites the scratch register, CA and CR0 before
// a scheduler yield can observe them. Registers are distinct by construction.
inline void reverse_lc_prefix(Context& c, uint32_t& cursor, uint32_t& remaining) {
  if (remaining < 2) return;
  const uint32_t budget = 1023u - (c.backedges & 1023u);
  if (!budget) return;
  const uint32_t n = remaining - 1 < budget ? remaining - 1 : budget;
  const uint32_t ea = cursor + 4;
  const uint32_t offset = ea - LC_BASE;
  // Validate the scalar tail too. An invalid load there would expose the
  // scratch state of the previous iteration. Fall back before any writes.
  if (offset >= 3 * LC_STEP || offset % LC_STEP + (n + 1) * 4 > LC_SIZE) return;
  auto* p = span(ea, n * 4, true);
  if (!p) return;
  for (uint32_t i = 0; i < n; ++i) {
    uint32_t word;
    std::memcpy(&word, p + i*4, sizeof word);
    word = __builtin_bswap32(word);
    std::memcpy(p + i*4, &word, sizeof word);
  }
  cursor += n * 4;
  remaining -= n;
  c.backedges += n;
}
}  // namespace ppc
