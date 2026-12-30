#include "../../runtime/driver/display_clock.h"
#include "../../runtime/gfx/presentation.h"
#include <cstdio>
#include <cmath>

// Feed exact host deadlines through the production presentation log. Skip a
// slot by resubmitting a picture, then lose another to a busy swapchain.
static bool presentation(unsigned hz) {
  using Log = gfx::PresentLog;
  driver::DisplayClock clock(hz);
  Log clean, lost;
  if (lost.cadence(hz).complete) return false;
  uint64_t ns = 0;
  for (unsigned tick = 0; tick < 600; ++tick) {
    const auto window = clock.advance();
    for (uint64_t i = 0; i < window.count; ++i) {
      const auto slot = window.first + i;
      const auto at = ns + uint64_t(window.phase(i) * window.duration.count());
      const auto when = Log::Clock::time_point{} +
          std::chrono::duration_cast<Log::Clock::duration>(std::chrono::nanoseconds(at));
      clean.add(slot, Log::Shown, when);
      lost.add(slot, slot == 7 ? Log::Again : slot == 8 ? Log::Busy : Log::Shown, when);
    }
    ns += window.duration.count();
  }
  const auto ok = clean.cadence(hz), bad = lost.cadence(hz);
  return ns == 10010000000ull && ok.complete && !ok.missing &&
         ok.intervals + 1 == (ns * hz + 999999999) / 1000000000 &&
         bad.complete && bad.intervals + 2 == ok.intervals && bad.missing == 2 &&
         bad.longest_gap == 2 && lost.count(Log::Again) == 1 && lost.count(Log::Busy) == 1 &&
         !lost.cadence(0).complete && !lost.cadence(1001).complete &&
         lost.report().find(std::to_string(hz) + " Hz target") != std::string::npos;
}

int main() {
  for (unsigned hz : {120u, 144u, 240u}) if (!presentation(hz)) return 4;
  for (unsigned hz : {0u, 50u, 60u, 120u, 144u, 165u, 240u, 360u, 1000u, 1001u}) {
    driver::DisplayClock clock(hz);
    uint64_t slots = 0, ns = 0;
    for (uint64_t tick = 0; tick < 60000; ++tick) {
      const auto w = clock.advance();
      ns += w.duration.count();
      if (ns != (tick + 1) * 1001000000000ULL / 60000 || w.first != slots) return 1;
      for (uint64_t i = 0; i < w.count; ++i, ++slots) {
        const double t = w.phase(i);
        if (!(t >= 0 && t < 1) || std::abs((tick + t)*hz*1001 - slots*60000) > 0.0001) return 2;
      }
    }
    if (slots != (hz <= 1000 ? hz * 1001 : 0)) return 3;
    std::printf("%u Hz: %llu scheduled slots in 1001 s\n", hz, (unsigned long long)slots);
  }
}
