// SPDX-License-Identifier: GPL-3.0-or-later
// The guest runs on one host thread. Only the state hash may consume
// this mapping's write records, between simulation ticks.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>

namespace platform {
inline void* map_watched_pages(size_t bytes) {
  return VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
}

template<size_t PageSize, size_t Count, typename F>
bool consume_writes(uint8_t* base, void* (&addresses)[Count], bool reset, F touched) {
  ULONG_PTR n = Count;
  DWORD granularity = 0;
  // Reserve enough entries for every guest page, even during initial load.
  // Every query must be complete. Non-reset queries deliberately return a
  // superset. When resetting, read and reset in the same operation.
  if (GetWriteWatch(reset ? WRITE_WATCH_FLAG_RESET : 0, base, PageSize * Count, addresses,
                    &n, &granularity) || granularity != PageSize || n > Count)
    return false;
  for (ULONG_PTR i = 0; i < n; ++i) {
    const uintptr_t at = uintptr_t(addresses[i]) - uintptr_t(base);
    if (at >= PageSize * Count || at % PageSize) return false;
    touched(uint32_t(at / PageSize));
  }
  return true;
}
}
