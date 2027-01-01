// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../runtime/driver/play_controls.h"
#include "../../runtime/driver/play_pads.h"
#include "../presentation/cases.h"

namespace {
using play::LocalControls;
using namespace os;
using namespace driver;

void parse() {
  for (const auto* bad : {"", "01234567", "01234567,0123456", "01234567,012345678",
                          "01234567;01234567", "01234567,01234568", "0x234567,01234567",
                          "01234567,01234567\n", "11234567,01234567", "01234567,02341567"})
    CHECK(!LocalControls::parse(bad));
  CHECK(LocalControls::parse("01234567,01234567").has_value());
  Options o{};
  o.game = "local";
  CHECK(!LocalControls::allowed(o,false,false));
  o.legacy_profile = true;
  CHECK(LocalControls::allowed(o,false,false));
  CHECK(!LocalControls::allowed(o,true,false));
  CHECK(!LocalControls::allowed(o,false,true));
  o.partial_archives = "partial";
  CHECK(!LocalControls::allowed(o,false,false));
  o.partial_archives = nullptr;
  o.probe_update_only = true;
  CHECK(!LocalControls::allowed(o,false,false));
  o.probe_update_only = false;
  o.game = "";
  CHECK(!LocalControls::allowed(o,false,false));
}

void seats() {
  auto controls = LocalControls::parse("10235467,01324567"); // P1 A/B and L/R, P2 X/Y
  CHECK(controls.has_value());
  if (!controls) return;
  landing::ActiveActors both{landing::Actor{0,0},landing::Actor{1,2}};
  auto one = both;
  one[1].reset();
  const Pad gc{PadKind::GameCube, PAD_A | PAD_L | PAD_PLUS, .5f, 0, 0, 0, .75f};
  const Pad pro{PadKind::Pro, PAD_X | PAD_DOWN};
  const Pads raw{{gc,pro}};
  auto pads = raw;
  controls->apply(pads,{});
  CHECK(pads.player[0].buttons == gc.buttons && pads.player[1].buttons == pro.buttons);
  pads = raw;
  controls->apply(pads,one);
  CHECK(pads.player[0].buttons == PAD_PLUS && !pads.player[0].right_trigger);
  CHECK(pads.player[1].buttons == pro.buttons);
  const Pads released{{{gc.kind}, {pro.kind}}};
  pads = released;
  controls->apply(pads,one);
  pads = raw;
  controls->apply(pads,one);
  CHECK(pads.player[0].buttons == (PAD_B | PAD_R | PAD_PLUS) && pads.player[0].left_x == .5f);
  CHECK(pads.player[0].right_trigger == .75f && !pads.player[0].left_trigger);
  CHECK(pads.player[1].buttons == pro.buttons);
  pads = released;
  controls->apply(pads,both);
  pads = raw;
  controls->apply(pads,both);
  CHECK(pads.player[1].buttons == (PAD_Y | PAD_DOWN));
  pads = raw;
  controls->apply(pads,{});
  CHECK(pads.player[0].buttons == PAD_PLUS && !pads.player[0].left_trigger);
  CHECK(pads.player[1].buttons == PAD_DOWN);
  pads = raw;
  pads.player[0].kind = PadKind::None;
  controls->apply(pads,both);
  CHECK(!pads.player[0].buttons && !pads.player[0].left_trigger && !pads.player[0].left_x);
  pads = raw;
  controls->apply(pads,both);
  CHECK(pads.player[0].buttons == PAD_PLUS && !pads.player[0].right_trigger);
  CHECK(pads.player[1].buttons == PAD_DOWN);
}

void focus_and_reconnect() {
  auto controls = LocalControls::parse("10234567,01324567");
  CHECK(controls.has_value());
  if (!controls) return;
  landing::ActiveActors actors{landing::Actor{0,0},landing::Actor{1,2}};
  play::PadSlots<2> slots;
  std::chrono::steady_clock::time_point now{};
  Pad reports[] = {{PadKind::Pro, PAD_A}, {PadKind::Pro, PAD_X | PAD_PLUS}};
  int reads = 0;
  const auto poll = [&](bool focused = true) {
    now += std::chrono::milliseconds(16);
    play::InputTiming::Frame samples;
    auto pads = slots.poll(focused, now, [&](unsigned port, Pad& sample) {
      ++reads;
      if (reports[port].kind == PadKind::None) return false;
      sample = reports[port];
      return true;
    }, [] { CHECK(false); return Pad{}; }, &samples);
    controls->apply(pads,actors,&samples);
    return pads;
  };
  auto pads = poll();
  CHECK(pads.player[0].buttons == PAD_B && pads.player[1].buttons == (PAD_Y | PAD_PLUS));
  const int before = reads;
  pads = poll(false);
  CHECK(before == reads && !pads.player[0].buttons && !pads.player[1].buttons);
  CHECK(pads.player[0].kind == PadKind::Pro && pads.player[1].kind == PadKind::Pro);
  reports[1].buttons = PAD_Y;
  pads = poll();
  CHECK(pads.player[0].buttons == PAD_B && pads.player[1].buttons == PAD_X);

  // Only P2 loses its fighter. The held Y cannot turn into a raw Y.
  actors[1].reset();
  reports[1].buttons |= PAD_PLUS;
  pads = poll();
  CHECK(pads.player[0].buttons == PAD_B && pads.player[1].buttons == PAD_PLUS);
  reports[1].buttons |= PAD_X;
  CHECK(poll().player[1].buttons == (PAD_X | PAD_PLUS));
  actors[1] = landing::Actor{1,3};
  CHECK(poll().player[1].buttons == PAD_PLUS);
  reports[1].buttons = PAD_Y;
  CHECK(!poll().player[1].buttons);
  reports[1].buttons |= PAD_X;
  CHECK(poll().player[1].buttons == PAD_Y);

  // Held Y and the unchanged A are blocked on reconnect. A focus gap
  // cannot release either one. P1 and P2's new presses stay live.
  reports[1] = {PadKind::None, PAD_X | PAD_Y};
  pads = poll();
  CHECK(pads.player[0].buttons == PAD_B && pads.player[1].kind == PadKind::None);
  CHECK(!pads.player[1].buttons);
  reports[1] = {PadKind::Pro, PAD_Y | PAD_A};
  CHECK(poll().player[1].kind == PadKind::None);
  now += std::chrono::seconds(2);
  pads = poll();
  CHECK(pads.player[0].buttons == PAD_B && !pads.player[1].buttons);
  CHECK(!poll(false).player[1].buttons);
  reports[0].buttons = PAD_B;
  reports[1].buttons |= PAD_X;
  pads = poll();
  CHECK(pads.player[0].buttons == PAD_A && pads.player[1].buttons == PAD_Y);
  reports[1].buttons = PAD_Y;
  CHECK(!poll().player[1].buttons);
  reports[1].buttons |= PAD_A;
  CHECK(poll().player[1].buttons == PAD_A);
  reports[1].buttons = 0;
  CHECK(!poll().player[1].buttons);
  reports[1].buttons = PAD_Y;
  reports[0] = {};
  pads = poll();
  CHECK(pads.player[0].kind == PadKind::None && pads.player[1].buttons == PAD_X);
}

void replacement() {
  auto controls = LocalControls::parse("01234567,01325467"); // P2 X/Y and L/R
  CHECK(controls.has_value());
  if (!controls) return;
  landing::ActiveActors both{landing::Actor{0,0},landing::Actor{1,2}};
  const auto p2 = [&](Pad raw) {
    Pads pads{{{PadKind::Pro},raw}};
    controls->apply(pads,both);
    return pads.player[1];
  };
  // Initial empty polls are not a disconnect. First connection works.
  CHECK(p2({}).kind == PadKind::None);
  CHECK(p2({PadKind::Pro, PAD_Y}).buttons == PAD_X);
  Pad gc{PadKind::GameCube, PAD_Y | PAD_R | PAD_DOWN, .25f, 0, 0, 0, .5f, .75f};
  auto mapped = p2(gc);
  CHECK(mapped.buttons == PAD_DOWN && mapped.left_x == .25f);
  CHECK(!mapped.left_trigger && !mapped.right_trigger);
  gc.buttons = PAD_Y | PAD_ZR;
  gc.left_trigger = 0;
  mapped = p2(gc);
  CHECK(mapped.buttons == PAD_ZR && !mapped.left_trigger);
  gc.buttons |= PAD_L;
  gc.left_trigger = .25f;
  mapped = p2(gc);
  CHECK(mapped.buttons == (PAD_R | PAD_ZR));
  CHECK(mapped.right_trigger == .25f && !mapped.left_trigger);
  gc.right_trigger = 0;
  gc.buttons = PAD_L;
  CHECK(p2(gc).buttons == PAD_R);
  gc.right_trigger = .5f;
  gc.buttons |= PAD_Y | PAD_R;
  mapped = p2(gc);
  CHECK(mapped.buttons == (PAD_X | PAD_L | PAD_R));
  CHECK(mapped.left_trigger == .5f && mapped.right_trigger == .25f);
}
} // namespace

int main() {
  const Case cases[] = {{"two maps and policy",parse},{"transitions",seats},
                        {"focus and reconnect",focus_and_reconnect},{"replacement",replacement}};
  return run_cases("offline controls",cases);
}
