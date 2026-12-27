// Save and load the whole game: guest memory, thread registers and thread stacks.
//
// A second copy of guest memory holds the last save. Each save keeps the old version of the pages that
// changed since the one before, so going back restores pages and never copies all of memory.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace state {
bool init();                      // allocates guest memory (ppc::g_memory) and starts the threads over
void forget();                    // drops all saves
void save(uint64_t frame);        // only between runs, never on a game thread
bool load(uint64_t frame);        // goes back; saves newer than `frame` are gone. false: no such save
void keep(int saves);             // how many to hold (default 16)
uint64_t hash_memory();           // of the pages marked as written: it cannot see a write that forgot to mark
struct Stats {
  uint64_t pages_saved, pages_loaded, stack_bytes;
  bool digest_fallback; // sticky for the process, so a mixed timing run cannot be published
};
extern Stats stats;               // of the last save and load
}
