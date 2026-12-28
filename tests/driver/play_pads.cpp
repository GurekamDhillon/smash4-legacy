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
  play::InputTiming::Frame measured;
  auto poll = [&](bool focused = true) {
    return slots.poll(focused, now, [&](unsigned port, Pad& pad) {
      ++reads[port];
      pad = {PadKind::Pro, buttons[port], 0.75f};
      return buttons[port] != 0;
    }, [&] {
      ++keys;
      return Pad{PadKind::Pro, PAD_A};
    }, &measured);
  };
  auto check = [](driver::Pads pads, uint32_t first, uint32_t second) {
    assert(pads.player[0].buttons == first && pads.player[1].buttons == second);
    assert(pads.player[0].kind == (first ? PadKind::Pro : PadKind::None));
    assert(pads.player[1].kind == (second ? PadKind::Pro : PadKind::None));
  };
  check(poll(), buttons[1], buttons[3]);  // Sparse ports, menu buttons stay on their channels.
  assert(measured.reads[0] && measured.reads[1]);
  assert(!measured.reads[0]->keyboard && !measured.reads[1]->keyboard);
  auto idle = poll(false);
  assert(!measured.reads[0] && !measured.reads[1]);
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
  assert(measured.reads[0] && measured.reads[0]->keyboard && !measured.reads[1]);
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
  // Deterministic host timestamps, no device or window needed.
  using Timing = play::InputTiming;
  Timing log(2);
  Timing::Frame frame;
  frame.reads[0] = Timing::Read{now, false};
  frame.reads[1] = Timing::Read{now + 250us, false};
  frame.returned(7, 8, true, now + 2ms);
  log.record(frame, now + 500us, now + 1ms);
  assert(log.groups[0][0].begin[0] == 0.5f && log.groups[0][0].done[0] == 1.f);
  assert(log.groups[1][0].begin[0] == 0.25f && log.groups[1][0].done[0] == 0.75f);
  assert(log.groups[0][0].shown[0] == 2.f && log.groups[1][0].shown[0] == 1.75f);
  Timing::Frame skipped;
  skipped.reads[0] = Timing::Read{now, false};
  skipped.returned(8, 8, true, now + 2ms); // repeated or rejected
  skipped.returned(8, 9, false, now + 2ms); // old picture
  assert(!skipped.shown);
  log.record(skipped, now, now + 1ms);
  log.record(frame, now + 500us, now + 1ms); // P1 at cap but P2 still eligible
  assert(log.groups[0][0].omitted == 1 && log.groups[0][0].shown.size() == 1);
  assert(log.groups[1][0].shown.size() == 2);
  Timing::Frame keys_only;
  keys_only.reads[0] = Timing::Read{now, true};
  log.record(keys_only, now - 1ms, now);  // reversed clock
  assert(log.groups[0][1].omitted == 1 && log.groups[0][1].begin.empty());
  log.record(keys_only, now + 1ms, now + 2ms);
  assert(log.groups[0][1].begin[0] == 1.f && log.groups[0][1].shown.empty());
  std::puts("PASS: per-seat read timestamps, step start/end and fresh accepted presents");
  std::puts("PASS: synthetic player slots, menu buttons, blur, hotplug, retry and fallback");
}
