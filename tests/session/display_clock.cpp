#include "../../runtime/driver/display_clock.h"
#include <cstdio>
#include <cmath>

int main() {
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
