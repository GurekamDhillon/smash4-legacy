// What became of every picture meant for the window, and how evenly they came. Only a picture the window took counts as
// shown. One that was lost because the window changed, was hidden or had no room is counted apart, by its reason.
// No graphics API here: tests can feed it made-up times.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace gfx {
// Half, 95%, 99% and all of these times are not above.
struct Spread {
  size_t count = 0;
  float p50 = 0, p95 = 0, p99 = 0, max = 0;
  static Spread of(std::vector<float> v) {
    Spread s;
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    auto at = [&](size_t percent) { return v[(v.size() * percent + 99) / 100 - 1]; };
    s = {v.size(), at(50), at(95), at(99), v.back()};
    return s;
  }
  std::string text() const {
    char t[96];
    std::snprintf(t, sizeof t, "p50 %.2f, p95 %.2f, p99 %.2f, max %.2f ms", p50, p95, p99, max);
    return count ? t : "not measured";
  }
};
class PresentLog {
public:
  using Clock = std::chrono::steady_clock;
  enum Outcome {
    Shown,                                       // the window took it
    Again,                                       // it took a picture it already had, because the host asked for that
    Backwards,                                   // older than the last one: not shown
    Hidden,                                      // the window has no size, for example minimized
    Busy,                                        // no free place within the time limit
    Out_of_date,                                 // the window changed. This one is lost
    Failed,                                      // the window or the card is gone
    Outcomes
  };
  static constexpr double tick = 1001. / 60;     // the game's frame in milliseconds

  // number: counts the game's pictures, one more for each. acquire and hand: milliseconds spent in the two calls that can wait.
  void add(uint64_t number, Outcome o, Clock::time_point when, double acquire = 0, double hand = 0) {
    ++outcomes_[o];
    if (o != Shown && o != Again) return;
    if (acquire_.size() < most) { acquire_.push_back((float)acquire); hand_.push_back((float)hand); }
    if (o == Again) return;
    if (any_) {
      if (number > last_) skipped_ += number - last_ - 1;
      if (number <= last_ || when < when_) ordered_ = false;
      const double ms = std::chrono::duration<double, std::milli>(when - when_).count();
      if (apart_.size() < most) apart_.push_back((float)ms);
      const auto missed = uint64_t(std::max(0., ms / tick - .5));    // ticks that went by without a new picture
      missed_ += missed;
      if (missed) { ++streak_; longest_streak_ = std::max(longest_streak_, streak_); } else streak_ = 0;
    }
    if (!any_) first_ = when;
    any_ = true; last_ = number; when_ = when;
  }
  bool any() const { return any_; }
  uint64_t last() const { return last_; }
  uint64_t count(Outcome o) const { return outcomes_[o]; }
  uint64_t shown() const { return outcomes_[Shown]; }
  // Count intervals between distinct picture numbers over the entire log,
  // even after the percentile sample fills up. This is a host submission
  // rate. It cannot verify unique RGB content or physical scanout.
  double accepted_hz() const {
    if (!ordered_ || shown() < 2 || when_ <= first_) return 0;
    return double(shown() - 1) / std::chrono::duration<double>(when_ - first_).count();
  }
  uint64_t skipped() const { return skipped_; }  // numbers that were never shown although a later one was
  uint64_t missed() const { return missed_; }
  uint64_t longest_streak() const { return longest_streak_; }          // late pictures in a row
  Spread apart() const { return Spread::of(apart_); }
  Spread acquire() const { return Spread::of(acquire_); }
  Spread hand() const { return Spread::of(hand_); }
  // Compare only gaps between distinct accepted pictures against a display
  // target. Repeats and retries cannot conceal an empty slot. This measures
  // host submissions, never physical scanout or the guest simulation rate.
  struct Cadence {
    uint64_t intervals = 0, missing = 0, longest_gap = 0;
    bool complete = false;
  };
  Cadence cadence(unsigned hz) const {
    Cadence result;
    if (!hz || hz > 1000 || apart_.empty()) return result;
    result.intervals = apart_.size();
    result.complete = result.intervals == shown() - 1;
    for (double ms : apart_) {
      const auto empty = uint64_t(std::max(0., ms * hz / 1000 - .5));
      result.missing += empty;
      result.longest_gap = std::max(result.longest_gap, empty);
    }
    return result;
  }
  std::string report() const {
    uint64_t all = 0;
    for (const auto n : outcomes_) all += n;
    if (!all) return "PRESENT not measured: no picture was handed to a window";
    char t[400];
    std::snprintf(t, sizeof t, "PRESENT %llu shown, %llu shown again, %llu skipped, %llu older than the last, %llu while hidden, %llu without room, %llu lost to a changed window, %llu failed\n"
                  "PRESENT %llu ticks of %.2f ms without a new picture, at most %llu late pictures in a row",
                  n(shown()), n(outcomes_[Again]), n(skipped_), n(outcomes_[Backwards]), n(outcomes_[Hidden]), n(outcomes_[Busy]), n(outcomes_[Out_of_date]), n(outcomes_[Failed]), n(missed_), tick, n(longest_streak_));
    auto text = std::string(t) + "\nPRESENT between pictures: " + apart().text() + "\nPRESENT waiting for a place: " + acquire().text() + "\nPRESENT handing over: " + hand().text();
    if (const double rate = accepted_hz(); rate > 0) {
      std::snprintf(t, sizeof t, "\nPRESENT distinct picture numbers accepted by host: %.3f Hz across %llu intervals",
                    rate, n(shown() - 1));
      text += t;
    }
    for (unsigned hz : {120u, 144u, 240u}) {
      const auto c = cadence(hz);
      if (!c.intervals) break;
      std::snprintf(t, sizeof t, "\nPRESENT host gaps against %u Hz target: %llu intervals%s, %llu estimated empty slots, longest gap %llu empty slots",
                    hz, n(c.intervals), c.complete ? "" : " (sample only)", n(c.missing), n(c.longest_gap));
      text += t;
    }
    return text;
  }

private:
  static constexpr size_t most = 1 << 20;
  static unsigned long long n(uint64_t v) { return v; }
  std::array<uint64_t, Outcomes> outcomes_{};
  bool any_ = false;
  uint64_t last_ = 0, skipped_ = 0, missed_ = 0, streak_ = 0, longest_streak_ = 0;
  bool ordered_ = true;
  Clock::time_point first_{}, when_{};
  std::vector<float> apart_, acquire_, hand_;
};
}  // namespace gfx
