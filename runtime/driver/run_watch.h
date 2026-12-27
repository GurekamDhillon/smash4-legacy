// Looks after a long run: which screens were black, how long one stood still, how fast it went and whether memory grows.
// It only looks at a small copy of each finished picture, some frames later, so nothing waits for it. What it writes comes
// from the game: it stays in private/.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../gfx/draw_bridge.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#ifdef _WIN32
extern "C" __declspec(dllimport) int __stdcall K32GetProcessMemoryInfo(void*, void*, unsigned long);
extern "C" __declspec(dllimport) void* __stdcall GetCurrentProcess();
#endif

namespace driver {
class RunWatch {
public:
  static constexpr uint64_t block = 600;
  // After each frame that was drawn. Call it before anybody takes the picture off the card.
  void after(uint64_t frame, const gfx::DrawBridge& bridge, gfx::Card* card) {
    const auto now = std::chrono::steady_clock::now();
    if (last_ != std::chrono::steady_clock::time_point{}) {
      auto& b = blocks_[frame / block];
      const double ms = std::chrono::duration<double, std::milli>(now - last_).count();
      b.ms += ms; b.longest = std::max(b.longest, ms); ++b.frames;
      b.left_out += bridge.draws_left_out() - left_out_;
      b.memory = memory(); b.textures = card ? card->texture_bytes() : 0;
    }
    left_out_ = bridge.draws_left_out();
    last_ = now;
    if (bridge.scan().swaps() != swaps_) {
      swaps_ = bridge.scan().swaps();
      const uint64_t id = bridge.scan().on_card(1);
      if (id && card && card->watch(id, frame)) {}
      else if (const auto* image = bridge.presented(1)) looks_[frame] = gfx::Look::of(frame, image->rgba.data(), image->rgba.size());
      else looks_[frame] = {frame, 0, 0, 0};             // a swap without anything for the TV
    }
    if (card) take(card->watched(false));
  }
  // Frames in which nothing was drawn on purpose do not count as slow or fast.
  void skipped() { last_ = {}; }
  // At the end, once.
  void report(gfx::Card* card, const char* path) {
    if (card) take(card->watched(true));
    std::vector<uint64_t> dark, empty;
    uint64_t still = 0, still_at = 0, run = 0, from = 0;
    const gfx::Look* before = nullptr;
    FILE* f = path ? std::fopen(path, "wb") : nullptr;
    if (f) std::fputs("frame lit_per_1000 changed\n", f);
    for (const auto& [frame, l] : looks_) {
      if (!l.cells) empty.push_back(frame);
      else if (l.dark()) dark.push_back(frame);
      const bool changed = !before || before->sum != l.sum || before->cells != l.cells;
      if (changed) { run = 0; from = frame; } else if (++run > still) { still = run; still_at = from; }
      before = &l;
      if (f) std::fprintf(f, "%llu %d %d\n", (unsigned long long)frame, l.cells ? int(uint64_t(l.lit) * 1000 / l.cells) : -1, changed);
    }
    if (f) std::fclose(f);
    std::fprintf(stderr, "SCREENS %zu shown on the TV, %zu black%s\n", looks_.size() - empty.size(), dark.size(), ranges(dark).c_str());
    if (!empty.empty()) std::fprintf(stderr, "SCREENS %zu swaps with nothing for the TV%s\n", empty.size(), ranges(empty).c_str());
    std::fprintf(stderr, "SCREENS the longest without any change: %llu, from frame %llu\n", (unsigned long long)(still ? still + 1 : 0), (unsigned long long)still_at);
    for (const auto& [n, b] : blocks_)
      std::fprintf(stderr, "PACE from frame %llu: %.1f a second, longest %.1f ms, %llu draws left out, %.0f MB of textures, %.0f MB in all\n", (unsigned long long)(n * block),
                   b.ms > 0 ? double(b.frames) * 1e3 / b.ms : 0., b.longest, (unsigned long long)b.left_out, double(b.textures) / 1e6, double(b.memory) / 1e6);
  }
  const std::map<uint64_t, gfx::Look>& looks() const { return looks_; }
  static uint64_t memory() {                             // what this program has in real memory
#ifdef _WIN32
    struct { unsigned long size, faults; size_t most, now, rest[6]; } m{};
    m.size = sizeof m;
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m) ? m.now : 0;
#else
    unsigned long long kb = 0;
    char line[128];
    FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return 0;
    while (std::fgets(line, sizeof line, f)) if (std::sscanf(line, "VmRSS: %llu", &kb) == 1) break;
    std::fclose(f);
    return kb * 1024;
#endif
  }

private:
  struct Block { double ms = 0, longest = 0; uint64_t frames = 0, left_out = 0, textures = 0, memory = 0; };
  std::map<uint64_t, gfx::Look> looks_;
  std::map<uint64_t, Block> blocks_;
  std::chrono::steady_clock::time_point last_{};
  uint64_t swaps_ = 0, left_out_ = 0;
  void take(const std::vector<gfx::Look>& seen) { for (const auto& l : seen) looks_[l.tag] = l; }
  static std::string ranges(const std::vector<uint64_t>& frames) {
    std::string out;
    unsigned n = 0;
    for (size_t i = 0; i < frames.size();) {
      size_t k = i;
      while (k + 1 < frames.size() && frames[k + 1] <= frames[k] + 1) ++k;
      if (n++ < 24) out += (out.empty() ? ": " : ", ") + std::to_string(frames[i]) + (k > i ? "-" + std::to_string(frames[k]) : "");
      i = k + 1;
    }
    return n > 24 ? out + " and " + std::to_string(n - 24) + " more stretches" : out;
  }
};
}  // namespace driver
