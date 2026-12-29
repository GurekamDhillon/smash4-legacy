// SPDX-License-Identifier: GPL-2.0-or-later
// Buffer and trust policy from Melee Unlocked, port/runtime/host/early_input_rules.h
// a5a891ee5fc1b2bebd5f8a1a3ee81fe8e556c0d4. Adapted for S4's packed controls.
// Hardware dead zones belong before encoding. Never apply byte-wise stick math here.
#pragma once
#include "pad_wire.h"
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace host::early_input {
constexpr int kPadBytes = pad_wire::size;
constexpr int kMaxEntries = 8;
struct Entry {
  int32_t target = 0;
  uint8_t pad[kPadBytes] = {};
  uint32_t revision = 0;
  // Receiver-local only. Retire these with the prediction itself on
  // eviction, target retreat, disable, confirmation or trust cutoff.
  uint64_t seen_us = 0, prior_us = 0;
  uint8_t prior[kPadBytes] = {};
  bool ordered_pair = false;
};

constexpr uint32_t kTrustPoints = 15, kTrustDrainFrames = 200, kTrustButtonCost = 3, kTrustAnalogCost = 1;
inline uint32_t early_cost(const uint8_t* before, const uint8_t* early, const uint8_t* real) {
  pad_wire::Values older, guess, actual;
  if (!pad_wire::decode(before, older) || !pad_wire::decode(early, guess) ||
      !pad_wire::decode(real, actual)) return kTrustButtonCost;
  auto wrong = [&](const pad_wire::Values& p) {
    return (p.buttons ^ actual.buttons) | ((p.kind ^ actual.kind) << 17);
  };
  auto off = [&](const pad_wire::Values& p) {
    auto delta = [&](int i) { return std::abs(p.axes[i] - actual.axes[i]); };
    return std::max(delta(0), delta(1)) + std::max(delta(2), delta(3))
           + std::max(std::abs(p.triggers[0] - actual.triggers[0]),
                      std::abs(p.triggers[1] - actual.triggers[1]));
  };
  if (wrong(guess) & ~wrong(older)) return kTrustButtonCost;
  return wrong(guess) == wrong(older) && off(guess) > off(older) ? kTrustAnalogCost : 0;
}

// The early pads held for one remote player, oldest target first, at most kMaxEntries. Only
// prediction reads it: a confirmed pad for a frame always replaces whatever was guessed for it.
class Buffer {
 public:
  // Adds or replaces (the newest word about one target frame stands). A full buffer drops its
  // oldest entry for a newer target and ignores a target older than everything it holds.
  // These travel unordered. With a revision (the sender's own count, from 1), what the sender said last
  // stands, whatever arrived last: a press and its release for one frame that change places on the way
  // no longer predict the button held. What it said later about an earlier frame also replaces what it
  // had said before about frames after it (a skipped frame moves the target back). Returns false when
  // the pad was already out of date.
  bool add(int32_t target, const uint8_t pad[kPadBytes], uint32_t revision = 0, uint64_t now_us = 0) {
    if (ignored_) return true;
    if (revision) {
      if (spent_ && !newer(revision, spent_)) return false;   // older than a pad for a frame already confirmed
      for (const Entry& e : entries_)
        if (e.revision && e.target <= target && !newer(revision, e.revision)) return false;
      entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [&](const Entry& e) {
        return e.revision && e.target > target && newer(revision, e.revision); }), entries_.end());
    }
    for (Entry& e : entries_) {
      if (e.target != target) continue;
      e.ordered_pair = e.revision && revision && now_us > e.seen_us;
      e.prior_us = e.seen_us;
      std::memcpy(e.prior, e.pad, kPadBytes);
      e.seen_us = now_us;
      std::memcpy(e.pad, pad, kPadBytes);
      e.revision = revision;
      return true;
    }
    if ((int)entries_.size() >= kMaxEntries) {
      if (target < entries_.front().target) return false;
      entries_.erase(entries_.begin());
    }
    size_t at = entries_.size();
    while (at > 0 && entries_[at - 1].target > target) --at;
    Entry e;
    e.target = target;
    e.seen_us = now_us;
    e.revision = revision;
    std::memcpy(e.pad, pad, kPadBytes);
    entries_.insert(entries_.begin() + (std::ptrdiff_t)at, e);
    return true;
  }
  // The confirmed pad for `frame` arrived (each frame once, in order): the early pad for it is judged. Returns true when
  // this one got the player's early pads ignored for the rest of the game.
  bool confirm(int32_t frame, const uint8_t pad[kPadBytes]) {
    uint8_t real[kPadBytes];
    std::memcpy(real, pad, kPadBytes);
    if (bucket_) --bucket_;
    if (real_frame_ == frame - 1 && !ignored_)
      for (const Entry& e : entries_)
        if (e.target == frame) {
          ++judged_;
          const uint32_t cost = early_cost(real_pad_, e.pad, real);
          if (cost) { ++worse_; bucket_ += cost * kTrustDrainFrames; }
          if (std::memcmp(e.pad, real, kPadBytes) == 0) ++exact_;
        }
    real_frame_ = frame;
    std::memcpy(real_pad_, real, kPadBytes);
    if (ignored_ || bucket_ <= kTrustPoints * kTrustDrainFrames) return false;
    ignored_ = true;
    entries_.clear();
    return true;
  }
  bool ignored() const { return ignored_; }
  // Unlike worse(), this decays with confirmed frames, so one bad sample
  // cannot permanently change an experimental replay policy.
  bool recent_harm() const { return bucket_ != 0; }
  // Early pads judged so far, how many were the pad that came, and how many were worse than repeating the one before.
  uint32_t judged() const { return judged_; }
  uint32_t exact() const { return exact_; }
  uint32_t worse() const { return worse_; }
  // A late revision targeting an already committed frame can supersede
  // an older prediction for a later target. Never score the late pad.
  void retire_revision(uint32_t revision) {
    if (!revision || (spent_ && !newer(revision, spent_))) return;
    spent_ = revision;
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [revision](const Entry& e) {
      return e.revision && !newer(e.revision, revision);
    }), entries_.end());
  }
  // The confirmed pads now reach `latest`: every early pad for a frame at or before it is spent.
  void drop_through(int32_t latest) {
    size_t n = 0;
    for (; n < entries_.size() && entries_[n].target <= latest; ++n)
      if (const uint32_t r = entries_[n].revision; r && (!spent_ || newer(r, spent_))) spent_ = r;
    if (n) entries_.erase(entries_.begin(), entries_.begin() + (std::ptrdiff_t)n);
  }
  // The pad to predict `frame` with when the confirmed pads only reach `latest` (latest < frame):
  // the newest early pad for a frame after `latest` and not after `frame`, or none.
  const Entry* best(int32_t frame, int32_t latest) const {
    const Entry* found = nullptr;
    for (const Entry& e : entries_) {
      if (e.target > latest && e.target <= frame) found = &e;
      if (e.target > frame) break;
    }
    return found;
  }
  const std::vector<Entry>& entries() const { return entries_; }
  void clear() { *this = Buffer(); }   // a new game: judged anew

 private:
  static bool newer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }
  std::vector<Entry> entries_;
  uint32_t spent_ = 0;   // the newest revision dropped as confirmed
  int32_t real_frame_ = -1;
  uint8_t real_pad_[kPadBytes] = {};
  uint32_t bucket_ = 0;   // in frames' worth of draining
  uint32_t judged_ = 0, exact_ = 0, worse_ = 0;
  bool ignored_ = false;
};

}  // namespace host::early_input
