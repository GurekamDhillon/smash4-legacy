// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

// Diagnostic only, on the host stack between slices. No clock or profiling
// state is exposed to the scheduler's decisions or captured in a checkpoint.
namespace sched::profile {
using Observer = void (*)(int thread, uint32_t entry, uint32_t last_return, uint64_t elapsed_ns);
inline Observer observe = nullptr;
}
