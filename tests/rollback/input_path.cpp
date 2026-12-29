// SPDX-License-Identifier: GPL-3.0-or-later
// Run with tests/driver/guest.c only. Poll, guest step, picture count and
// host accounting are real. Ports and window outcomes are injected.
#include "../../runtime/driver/play_pads.h"
#include <array>
#include <cstdio>
#include <cstdlib>

namespace {
using Clock = std::chrono::steady_clock;
using Log = gfx::PresentLog;
constexpr int depth = 7;
static_assert(driver::PLAYERS == 2);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "input path failed line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// P1 drives HPAD and P2 drives KPAD in the synthetic guest. Each first
// stick sample must produce a distinct draw command in the same step.
driver::Pads input(int mask, int tick, int unplug) {
  driver::Pads pads{};
  pads.player[0].kind = os::PadKind::GameCube;
  pads.player[1].kind = os::PadKind::Pro;
  if (!tick && (mask & 1)) pads.player[0].left_x = .75f;
  if (!tick && (mask & 2)) pads.player[1].left_x = -.5f;
  if (tick == 5) pads.player[unplug] = {};
  return pads;
}

uint64_t replay(int mask, int unplug) {
  const auto first = driver::frame();
  driver::capture();
  std::array<driver::Hashes,depth> expected;
  for (int t = 0; t < depth; ++t) {
    CHECK(driver::step(input(mask,t,unplug)) == driver::Step::Done);
    expected[t] = driver::hashes();
  }
  CHECK(driver::restore(first) && driver::frame() == first);
  play::PadSlots<4> slots;
  play::InputTiming timing(depth);
  Log output;
  const auto origin = Clock::now();
  constexpr Log::Outcome outcomes[] = {Log::Shown, Log::Busy, Log::Again,
      Log::Hidden, Log::Out_of_date, Log::Shown, Log::Shown};
  for (int t = 0; t < depth; ++t) {
    const auto ports = input(mask,t,unplug);
    play::InputTiming::Frame markers;
    // Only the disconnected-port retry clock advances by two seconds.
    const auto poll = origin + std::chrono::seconds(t == 6 ? 2 : 0);
    const auto pads = slots.poll(true, poll, [&](unsigned port, os::Pad& pad) {
      if (port != 1 && port != 3) return false;
      pad = ports.player[port == 1 ? 0 : 1];
      return pad.kind != os::PadKind::None;
    }, []() -> os::Pad { std::abort(); }, &markers);
    const auto before = driver::pictures();
    const auto begin = Clock::now();
    CHECK(driver::step(pads) == driver::Step::Done);
    const auto done = Clock::now();
    CHECK(driver::frame() == first + t + 1 && driver::pictures() == before + 1);
    const auto shown = output.shown();
    const auto number = outcomes[t] == Log::Again ? output.last() : driver::pictures();
    output.add(number, outcomes[t], Clock::now());
    const auto returned = Clock::now();
    markers.returned(shown, output.shown(), number > before, returned);
    timing.record(markers, begin, done);
    CHECK(driver::hashes() == expected[t]);
    CHECK(bool(markers.shown) == (outcomes[t] == Log::Shown));
    for (int seat = 0; seat < 2; ++seat) {
      const bool read = t != 5 || seat != unplug;
      CHECK(bool(markers.reads[seat]) == read);
      const auto& g = timing.groups[seat][0];
      CHECK(g.begin.size() == size_t(t + 1 - (t >= 5 && seat == unplug)));
      CHECK(g.done.size() == g.begin.size() && !g.omitted);
      CHECK(g.shown.size() == size_t(1 + (t >= 5 && seat != unplug) + (t == 6)));
      if (!read) continue;
      const auto& sample = *markers.reads[seat];
      CHECK(!sample.keyboard && sample.at <= begin);
      auto ms = [&](auto end) { return std::chrono::duration<float,std::milli>(end - sample.at).count(); };
      CHECK(g.begin.back() == ms(begin) && g.done.back() == ms(done));
      if (markers.shown) CHECK(g.shown.back() == ms(returned));
    }
  }
  CHECK(output.shown() == 3 && output.count(Log::Again) == 1);
  CHECK(driver::restore(first));
  return expected[0].drawn;
}
}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  CHECK(driver::start(argv[1], {}));
  for (int t = 0; t < 20; ++t) CHECK(driver::step(input(0,0,0)) == driver::Step::Done);
  std::array<uint64_t,4> draws{};
  for (int mask = 0; mask < 4; ++mask) {
    draws[mask] = replay(mask,0);
    CHECK(draws[mask] == replay(mask,1));
    for (int i = 0; i < mask; ++i) CHECK(draws[i] != draws[mask]);
  }
  std::puts("PASS synthetic two-seat timing: 8 seven-step replays, 56 matching rows, 4 distinct first draws. No hardware or scanout measured.");
}
