// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone C++20 test. No window, game, hardware or system input APIs.
#include "../../runtime/driver/play_pads.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace std::chrono_literals;
  using namespace os;
  play::PadSlots<4> slots;
  std::chrono::steady_clock::time_point now{};
  uint32_t buttons[4] = {0, PAD_PLUS | PAD_UP, 0, PAD_B | PAD_DOWN};
  int reads[4]{}, keys = 0;
  auto poll = [&](bool focused = true) {
    return slots.poll(focused, now, [&](unsigned port, Pad& pad) {
      ++reads[port];
      pad = {PadKind::Pro, buttons[port], 0.75f};
      return buttons[port] != 0;
    }, [&] {
      ++keys;
      return Pad{PadKind::Pro, PAD_A};
    });
  };
  auto check = [](driver::Pads pads, uint32_t first, uint32_t second) {
    assert(pads.player[0].buttons == first && pads.player[1].buttons == second);
    assert(pads.player[0].kind == (first ? PadKind::Pro : PadKind::None));
    assert(pads.player[1].kind == (second ? PadKind::Pro : PadKind::None));
  };
  check(poll(), buttons[1], buttons[3]);  // Sparse ports, menu buttons stay on their channels.
  auto idle = poll(false);
  for (auto p : idle.player) assert(p.kind == PadKind::Pro && !p.buttons && !p.left_x);
  for (int n : reads) assert(n == 1);
  buttons[1] = 0;
  check(poll(), 0, buttons[3]);
  buttons[1] = PAD_LEFT;
  now += 1999ms;
  check(poll(), 0, buttons[3]);
  assert(reads[1] == 2 && keys == 0);
  now += 1ms;
  check(poll(), buttons[1], buttons[3]);
  buttons[0] = PAD_X;
  check(poll(), buttons[1], buttons[3]); // Neither player is displaced by a new lower port.
  assert(reads[0] == 1);
  buttons[3] = 0;
  check(poll(), buttons[1], buttons[0]);
  buttons[1] = buttons[0] = 0;
  check(poll(), PAD_A, 0);
  idle = poll(false);
  assert(keys == 1 && idle.player[0].kind == PadKind::Pro && !idle.player[0].buttons);
  assert(idle.player[1].kind == PadKind::None);
  now += 2s;
  buttons[0] = PAD_MINUS;
  check(poll(), 0, buttons[0]);  // P2 returns before P1.
  now += 2s;
  buttons[1] = PAD_PLUS;
  check(poll(), buttons[1], buttons[0]);
  assert(keys == 1);
  std::puts("PASS: synthetic player slots, menu buttons, blur, hotplug, retry and fallback");
}
