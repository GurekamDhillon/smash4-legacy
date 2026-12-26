// What the graphics chip wrote, kept apart from guest memory. The game's own memory is never touched, so going back
// in time stays exact, and everything the chip reads later still sees its results.
//
// Each cache line of 32 bytes remembers what the guest had there at that moment. The console's processor writes whole
// lines back, so once the game changes any byte of a line, the game's whole line counts again. Nobody has to tell us.
// Only a line written again with exactly its old bytes goes unnoticed.
//
// Vertices that a graphics card streamed out can stay on the card: `hold` notes where. They become bytes here only when
// somebody needs them as bytes.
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
  // Fetches held bytes from the card: its own offset and how many.
  using Fetch = bool (*)(void* card, uint32_t offset, uint32_t bytes, uint8_t* to);
  Fetch fetch = nullptr;
  void* card = nullptr;
  uint64_t settled() const { return settled_; }  // how often held bytes had to come back

  bool hold(uint32_t at, uint32_t count, uint32_t offset) {
    const auto* now = at && count ? ppc::span(at, count, false) : nullptr;
    if (!now || !replace(at, count)) return false;
    held_.push_back({at, count, offset, {now, now + count}});
    return true;
  }
  // Where the card has all of these bytes, or false. Not when the game has written there since.
  bool on_card(uint32_t at, uint32_t count, uint32_t& offset) const {
    for (const auto& h : held_) if (at >= h.at && uint64_t(at) + count <= uint64_t(h.at) + h.count) {
      const auto* now = ppc::span(at, count, false);
      if (!now || std::memcmp(now, &h.seen[at - h.at], count)) return false;
      offset = h.offset + (at - h.at);
      return true;
    }
    return false;
  }
  bool holds(uint32_t at, uint32_t count) const {
    for (const auto& h : held_) if (at < uint64_t(h.at) + h.count && h.at < uint64_t(at) + count) return true;
    return false;
  }
  // Held bytes in this range become ordinary ones.
  bool settle(uint32_t at, uint32_t count) const { return settle([&](const Held& h) { return at < uint64_t(h.at) + h.count && h.at < uint64_t(at) + count; }); }
  // The card wants this part of its own buffer back.
  bool vacate(uint32_t offset, uint32_t count) const { return settle([&](const Held& h) { return offset < uint64_t(h.offset) + h.count && h.offset < uint64_t(offset) + count; }); }

  bool write(uint32_t at, const uint8_t* bytes, uint32_t count) { return replace(at, count) && write_bytes(at, bytes, count); }
private:
  bool write_bytes(uint32_t at, const uint8_t* bytes, uint32_t count) const {
    return each(at, count, [&](Page& page, uint32_t from, uint32_t n, uint32_t done) {
      std::memcpy(&page.ours[from], bytes + done, n);
      for (uint32_t i = 0; i < n; ++i) { page.valid.set(from + i); page.lost.reset(from + i); }
    });
  }
public:
  // The chip wrote here in a form we cannot express as bytes. Reading it is refused until something replaces it.
  bool lose(uint32_t at, uint32_t count) {
    return replace(at, count) && each(at, count, [&](Page& page, uint32_t from, uint32_t n, uint32_t) {
      for (uint32_t i = 0; i < n; ++i) { page.valid.reset(from + i); page.lost.set(from + i); }
    });
  }
  // The bytes as the chip sees them, or nullptr. Points into guest memory when nothing of ours is there.
  const uint8_t* read(uint32_t at, uint32_t count, std::vector<uint8_t>& copy) const {
    const uint8_t* guest = at && count ? ppc::span(at, count, false) : nullptr;
    if (!guest || (!held_.empty() && !settle(at, count))) return nullptr;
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
  void clear() { pages_.clear(); held_.clear(); }

private:
  struct Page { std::array<uint8_t, 4096> ours, seen; std::bitset<4096> valid, lost; std::bitset<128> lines; };
  struct Held { uint32_t at, count, offset; std::vector<uint8_t> seen; };
  // Reading may turn held bytes into ordinary ones. What the chip sees does not change by that.
  mutable std::map<uint32_t, Page> pages_;
  mutable std::vector<Held> held_;
  mutable uint64_t settled_ = 0;
  // Something new covers this range. What it covers whole is forgotten, the rest has to be fetched first.
  bool replace(uint32_t at, uint32_t count) {
    std::erase_if(held_, [&](const Held& h) { return h.at >= at && uint64_t(h.at) + h.count <= uint64_t(at) + count; });
    return held_.empty() || settle(at, count);
  }
  template <typename F> bool settle(F which) const {
    for (size_t i = 0; i < held_.size();) {
      if (!which(held_[i])) { ++i; continue; }
      const Held h = std::move(held_[i]);
      held_.erase(held_.begin() + (ptrdiff_t)i);
      std::vector<uint8_t> bytes(h.count);
      ++settled_;
      const auto* now = ppc::span(h.at, h.count, false);
      if (!now || !fetch || !fetch(card, h.offset, h.count, bytes.data())) return false;
      // Lines the game wrote since then are the game's
      for (uint32_t from = 0; from < h.count;) {
        const uint32_t until = std::min(h.count, ((h.at + from) / 32 + 1) * 32 - h.at);
        if (!std::memcmp(now + from, &h.seen[from], until - from) && !write_bytes(h.at + from, &bytes[from], until - from)) return false;
        from = until;
      }
    }
    return true;
  }
  template <typename F> bool each(uint32_t at, uint32_t count, F use) const {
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
