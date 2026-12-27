// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/driver/present_pacing.h"
#include <cassert>

int main() {
  using namespace std::chrono_literals;
  driver::PresentPacing p;
  const driver::PresentPacing::Time start{};
  p.after(0, start);          // minimized
  p.after(1, start + 16ms);   // success
  p.after(1, start + 32ms);   // timeout
  p.after(1, start + 48ms);   // out of date, repair succeeds
  assert(p.apart.empty());
  p.after(2, start + 64ms);   // suboptimal, accepted
  p.after(3, start + 80ms);   // success
  p.after(3, start + 96ms);   // device lost
  assert(p.attempts == 7 && p.queued == 3);
  assert(p.apart.size() == 2 && p.apart[0] == 48.f && p.apart[1] == 16.f);
  assert(p.last == start + 80ms);
}
