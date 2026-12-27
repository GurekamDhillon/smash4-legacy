// Which part of our own side the time goes to. One part is on at any moment, so nothing counts twice, and changing it costs
// a few nanoseconds: it stays on in every run, because the real game only runs on somebody else's computer.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#if defined(__x86_64__) || defined(_M_X64)
#include <x86intrin.h>
#endif

namespace gfx {
class Phases {
public:
  enum Phase : unsigned {
    Elsewhere,                                   // not ours: the game, mostly
    Commands, Changes, Packets, Surfaces, Shaders, Corners, Textures, Looking, Sending, Targets, Data, Recording, Handing, Waiting, Count
  };
  static constexpr const char* names[Count] = {"", "reading commands", "changes the game tells", "collecting a draw", "surfaces", "programs", "corners", "textures", "looking at their bytes", "sending them",
                                               "targets", "vertices and constants", "recording", "handing over", "waiting"};
  uint64_t commands = 0, changes = 0;            // how many
  Phase enter(Phase to) {
    const uint64_t t = ticks();
    spent_[phase_] += t - last_; last_ = t;
    return std::exchange(phase_, to);
  }
  // For as long as it lives. Then the one before is on again. Nobody to tell: nothing happens.
  class In {
  public:
    In(Phases* all, Phase to) : all_(all), before_(all ? all->enter(to) : Elsewhere) {}
    ~In() { if (all_) all_->enter(before_); }
    In(const In&) = delete;
    In& operator=(const In&) = delete;

  private:
    Phases* all_;
    Phase before_;
  };
  // Since the start, or since a copy was made
  std::array<double, Count> milliseconds(const Phases* since = nullptr) const {
    const uint64_t all = ticks() - first_;
    const double each = all ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began_).count() / double(all) : 0;
    std::array<double, Count> ms;
    for (unsigned i = 0; i < Count; ++i) ms[i] = double(spent_[i] - (since ? since->spent_[i] : 0)) * each;
    return ms;
  }
  // The largest first
  static std::string text(std::array<double, Count> ms, double frames = 1) {
    std::array<unsigned, Count> order;
    for (unsigned i = 0; i < Count; ++i) { order[i] = i; ms[i] /= frames; }
    for (unsigned i = 1; i < Count; ++i) for (unsigned k = i; k > 1 && ms[order[k]] > ms[order[k - 1]]; --k) std::swap(order[k], order[k - 1]);
    std::string out;
    char one[96];
    for (unsigned i = 1; i < Count; ++i) { std::snprintf(one, sizeof one, "%s%s %.2f", i > 1 ? ", " : "", names[order[i]], ms[order[i]]); out += one; }
    return out;
  }

private:
  static uint64_t ticks() {
#if defined(__x86_64__) || defined(_M_X64)
    return __rdtsc();                            // the same speed on all processors that have AVX2, which this program needs
#else
    return uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
  }
  std::array<uint64_t, Count> spent_{};
  Phase phase_ = Elsewhere;
  uint64_t first_ = ticks(), last_ = first_;
  std::chrono::steady_clock::time_point began_ = std::chrono::steady_clock::now();
};
}  // namespace gfx
