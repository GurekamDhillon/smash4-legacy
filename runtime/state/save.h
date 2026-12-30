// Save and load the whole game: guest memory, thread registers and thread stacks.
//
// A second copy of guest memory holds the last save. Each save keeps the old version of the pages that
// changed since the one before, so going back restores pages and never copies all of memory.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace state {
// Host caches can rebuild lazily after guest memory is reset or restored.
inline uint64_t memory_epoch = 0;
bool init();                      // allocates guest memory (ppc::g_memory) and starts the threads over
void forget();                    // drops all saves
void save(uint64_t frame);        // only between runs, never on a game thread
bool load(uint64_t frame);        // goes back; saves newer than `frame` are gone. false: no such save
// Optional observer of pages copied back, including writes of identical bytes.
// Receives nonempty contiguous runs in backing order, translated to guest
// addresses (RAM, MEM1, bucket, then each locked cache). No calls on failure.
// Buffer only: memory and threads are not ready until load returns. Do not
// reenter state. If a bounded buffer overflows, invalidate the entire guest.
using RestoredRange = void (*)(void* userdata, uint32_t at, uint32_t bytes) noexcept;
bool load(uint64_t frame, RestoredRange emit, void* userdata);
void keep(int saves);             // how many to hold (default 16)
uint64_t hash_memory();           // of the pages marked as written: it cannot see a write that forgot to mark
struct Stats {
  uint64_t pages_saved, pages_loaded, stack_bytes;
  bool digest_fallback; // sticky for the process, so a mixed timing run cannot be published
};
extern Stats stats;               // of the last save and load
}
