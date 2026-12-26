// What the graphics chip wrote, kept apart from guest memory. The game's own memory is never touched, so going back
// in time stays exact, and everything the chip reads later still sees its results.
//
// Each cache line of 32 bytes remembers what the guest had there at that moment. The console's processor writes whole
// lines back, so once the game changes any byte of a line, the game's whole line counts again. Nobody has to tell us.
// Only a line written again with exactly its old bytes goes unnoticed.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../ppc/ppc.h"
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace gfx {
class GpuMemory {
public:
  bool write(uint32_t at, const uint8_t* bytes, uint32_t count) {
    return each(at, count, [&](Page& page, uint32_t from, uint32_t n, uint32_t done) {
      std::memcpy(&page.ours[from], bytes + done, n);
      for (uint32_t i = 0; i < n; ++i) { page.valid.set(from + i); page.lost.reset(from + i); }
    });
  }
  // The chip wrote here in a form we cannot express as bytes. Reading it is refused until something replaces it.
  bool lose(uint32_t at, uint32_t count) {
    return each(at, count, [&](Page& page, uint32_t from, uint32_t n, uint32_t) {
      for (uint32_t i = 0; i < n; ++i) { page.valid.reset(from + i); page.lost.set(from + i); }
    });
  }
  // The bytes as the chip sees them, or nullptr. Points into guest memory when nothing of ours is there.
  const uint8_t* read(uint32_t at, uint32_t count, std::vector<uint8_t>& copy) const {
    const uint8_t* guest = at && count ? ppc::span(at, count, false) : nullptr;
    if (!guest) return nullptr;
    const uint32_t last = (at + count - 1) >> 12;
    auto page = pages_.lower_bound(at >> 12);
    if (page == pages_.end() || page->first > last) return guest;
    copy.assign(guest, guest + count);
    for (; page != pages_.end() && page->first <= last; ++page) {
      const auto& p = page->second;
      const uint32_t start = page->first << 12;
      const auto* now = ppc::span(start, 4096, false);
      if (!now) return nullptr;
      const uint32_t from = std::max(at, start) - start, until = uint32_t(std::min<uint64_t>(uint64_t(at) + count, uint64_t(start) + 4096) - start);
      for (uint32_t i = from; i < until;) {
        const uint32_t line = i & ~31u, stop = std::min(line + 32, until);
        if (p.lines[line / 32] && !std::memcmp(now + line, &p.seen[line], 32))
          for (; i < stop; ++i) {
            if (p.lost[i]) return nullptr;
            if (p.valid[i]) copy[start + i - at] = p.ours[i];
          }
        i = stop;
      }
    }
    return copy.data();
  }
  void clear() { pages_.clear(); }

private:
  struct Page { std::array<uint8_t, 4096> ours, seen; std::bitset<4096> valid, lost; std::bitset<128> lines; };
  std::map<uint32_t, Page> pages_;
  template <typename F> bool each(uint32_t at, uint32_t count, F use) {
    if (!count) return true;
    if (!at || !ppc::span(at, count, false)) return false;
    for (uint32_t done = 0; done < count;) {
      const uint32_t from = (at + done) & 4095, n = std::min(count - done, 4096 - from);
      const auto* now = ppc::span((at + done) & ~4095u, 4096, false);
      if (!now) return false;
      auto& page = pages_[(at + done) >> 12];
      for (uint32_t line = from & ~31u; line < from + n; line += 32) {
        if (page.lines[line / 32] && std::memcmp(now + line, &page.seen[line], 32))
          for (uint32_t i = line; i < line + 32; ++i) { page.valid.reset(i); page.lost.reset(i); }
        std::memcpy(&page.seen[line], now + line, 32);
        page.lines.set(line / 32);
      }
      use(page, from, n, done);
      done += n;
    }
    return true;
  }
};
inline const uint8_t* chip_bytes(const GpuMemory* memory, uint32_t at, uint32_t count, std::vector<uint8_t>& copy) {
  return memory ? memory->read(at, count, copy) : ppc::span(at, count, false);
}
}  // namespace gfx
