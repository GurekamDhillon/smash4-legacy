#pragma once
#include <chrono>
#include <cstdint>

namespace driver {
// One call per confirmed local tick. Display slots belong to [tick, tick+1).
// Slot numbers describe deadlines only, never GPU submissions or new pictures.
struct DisplayClock {
  using Ns = std::chrono::nanoseconds;
  struct Window {
    uint64_t first, count;
    uint32_t offset, span;
    Ns duration;
    double phase(uint64_t index) const {
      return double(offset + index * 60000) / span; // index < count
    }
  };
  // Zero disables additional display scheduling. Reset on a new timeline.
  explicit DisplayClock(unsigned hz = 0) : span(hz <= 1000 ? hz * 1001 : 0) {}
  Window advance() {
    // 1001/60000 seconds = 16,683,333 + 1/3 ns.
    residue = (residue + 1) % 3;
    const unsigned count = (span + 59999 - offset) / 60000;
    Window result{slot, count, offset, span, Ns(16683333 + (residue == 0))};
    slot += count;
    offset += count * 60000;
    offset -= span;
    return result;
  }
private:
  uint64_t slot = 0;
  unsigned span, offset = 0, residue = 0;
};
}
