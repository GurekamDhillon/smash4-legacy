// SPDX-License-Identifier: GPL-3.0-or-later
// Host markers only. Read completion is neither the USB timestamp nor an
// input transition. An accepted present return is not monitor scanout.
#pragma once
#include "driver.h"
#include "../gfx/presentation.h"
#include <optional>

namespace play {
struct InputTiming {
  using Time = std::chrono::steady_clock::time_point;
  struct Read { Time at; bool keyboard; bool cube = false; unsigned port = 0; };
  struct Group {
    std::vector<float> begin, done, shown;
    uint64_t omitted = 0;
  };
  Group groups[driver::PLAYERS][3];
  size_t limit;
  explicit InputTiming(uint64_t frames) : limit(size_t(std::min<uint64_t>(frames, 65536))) {
    for (auto& seat : groups) for (auto& g : seat) {
      g.begin.reserve(limit);
      g.done.reserve(limit);
      g.shown.reserve(limit);
    }
  }
  // Each step owns a fresh set of reads. Never associate a skipped frame
  // with a later present. Again (repeating the last image) is excluded too.
  struct Frame {
    std::optional<Read> reads[driver::PLAYERS];
    std::optional<Time> shown;
    void returned(uint64_t previous, uint64_t current, bool new_picture, Time now) {
      if (new_picture && current > previous && current - previous == 1) shown = now;
    }
  };
  void record(const Frame& frame, Time begin, Time done) {
    for (int i = 0; i < driver::PLAYERS; ++i) if (frame.reads[i]) {
      const auto& r = *frame.reads[i];
      auto& g = groups[i][r.cube ? 2 : int(r.keyboard)];
      if (g.begin.size() == limit || r.at > begin || done < begin) { ++g.omitted; continue; }
      auto ms = [&](Time t) { return std::chrono::duration<float, std::milli>(t - r.at).count(); };
      g.begin.push_back(ms(begin));
      g.done.push_back(ms(done));
      if (frame.shown && *frame.shown >= done) g.shown.push_back(ms(*frame.shown));
    }
  }
  void report() const {
    for (int i = 0; i < driver::PLAYERS; ++i) for (int k = 0; k < 3; ++k) {
      const auto& g = groups[i][k];
      if (g.begin.empty() && !g.omitted) continue;
      std::fprintf(stderr, "HOST READ P%d %s: %zu samples, %llu omitted; to step start %s; to step end %s; "
                   "to new present return (%zu) %s (no scanout)\n", i+1, k == 2 ? "GameCube" : (k ? "keyboard" : "XInput"),
                   g.begin.size(), (unsigned long long)g.omitted, gfx::Spread::of(g.begin).text().c_str(),
                   gfx::Spread::of(g.done).text().c_str(), g.shown.size(), gfx::Spread::of(g.shown).text().c_str());
    }
  }
};
}  // namespace play
