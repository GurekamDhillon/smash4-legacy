// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrono>
#include <cstdint>
#include <vector>

namespace driver {
// Host times after present() returns, not display scanout times. A successful
// swapchain repair can skip a picture. A failed repair can follow an accepted one.
struct PresentPacing {
  using Time = std::chrono::steady_clock::time_point;
  uint64_t attempts = 0, queued = 0;
  Time last{};
  std::vector<float> apart;

  PresentPacing() { apart.reserve(1 << 16); }

  void after(uint64_t total, Time now) {
    ++attempts;
    if (total == queued) return;
    if (queued && apart.size() < apart.capacity())
      apart.push_back(std::chrono::duration<float, std::milli>(now - last).count());
    queued = total;
    last = now;
  }
};
}  // namespace driver
