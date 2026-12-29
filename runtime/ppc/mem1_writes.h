// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ppc.h"

namespace ppc {
// CPU writes to MEM1 pass through region(). State resets and restores
// update the backing store directly, so they also advance these counters.
// Like g_dirty, these are host metadata owned by the guest thread.
inline uint64_t mem1_writes[MEM1_SIZE >> PAGE_SHIFT]{};
inline void note_backing_write(uint32_t page) {
  const uint32_t index = page - (RAM_SIZE >> PAGE_SHIFT);
  if (index < (MEM1_SIZE >> PAGE_SHIFT)) ++mem1_writes[index];
}
}  // namespace ppc
