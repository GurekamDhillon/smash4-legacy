// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace mu_net {
// The last 600 distinct confirmed checks, in frame order. Confirmation may skip
// frame numbers after a correction, so indexing by frame % capacity loses data.
class ChecksumHistory {
 public:
  void clear() { start_ = count_ = 0; }

  const uint32_t* find(int32_t frame) const {
    if (!count_) return nullptr;
    const auto& last = at(count_ - 1);
    if (frame > last.frame || frame < at(0).frame) return nullptr;
    // Most remote checks arrive a few consecutive frames behind.
    const auto age = static_cast<uint32_t>(last.frame) - static_cast<uint32_t>(frame);
    if (age < count_ && at(count_ - 1 - age).frame == frame)
      return &at(count_ - 1 - age).value;
    const auto pos = lower(frame);
    return pos < count_ && at(pos).frame == frame ? &at(pos).value : nullptr;
  }

  // The native driver commits immutable checks. The legacy input API permits
  // revisions and out-of-order inserts. Both evict only the smallest frame.
  bool record(int32_t frame, uint32_t value, bool replace = false) {
    std::size_t pos = count_;
    if (count_ && frame <= at(count_ - 1).frame) {
      pos = frame == at(count_ - 1).frame ? count_ - 1 : lower(frame);
      if (at(pos).frame == frame) {
        if (replace) at(pos).value = value;
        return at(pos).value == value;
      }
    }
    if (count_ == entries_.size()) {
      if (!pos) return true; // this older insertion would immediately be evicted
      start_ = (start_ + 1) % entries_.size();
      --pos;
      --count_;
    }
    for (auto i = count_; i > pos; --i) at(i) = at(i - 1);
    at(pos) = {frame, value};
    ++count_;
    return true;
  }

 private:
  struct Entry { int32_t frame; uint32_t value; };
  std::array<Entry, 600> entries_{};
  std::size_t start_ = 0, count_ = 0;
  const Entry& at(std::size_t i) const { return entries_[(start_ + i) % entries_.size()]; }
  Entry& at(std::size_t i) { return entries_[(start_ + i) % entries_.size()]; }
  std::size_t lower(int32_t frame) const {
    std::size_t lo = 0, hi = count_;
    while (lo < hi) {
      auto mid = (lo + hi) / 2;
      if (at(mid).frame < frame) lo = mid + 1;
      else hi = mid;
    }
    return lo;
  }
};
} // namespace mu_net
