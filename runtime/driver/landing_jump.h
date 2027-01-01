// SPDX-License-Identifier: GPL-3.0-or-later
// US v304 pilot. The default build recognizes two neutral-air
// landings. Offline callers can explicitly select directional windows.
// A private build may instead supply measured directional timings.
// The ordinary jump path and all other actions
// stay in the title. No reads or filtering in a stock session.
#pragma once
#include "driver.h"
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string_view>

namespace driver::landing {
using Windows = std::array<unsigned, PLAYERS>;
// An explicit diagnostic binding, independent of the window duration.
// Observe the existing pad bits. Never synthesize X from another input.
using JumpButtons = std::array<uint32_t, PLAYERS>;
constexpr JumpButtons default_buttons{os::PAD_X, os::PAD_X};
inline std::optional<JumpButtons> parse_buttons(std::string_view text) {
  if (text.size()!=3 || text[1]!=',') return {};
  JumpButtons buttons{};
  for (unsigned i=0;i<PLAYERS;++i) {
    if (text[i*2]=='x') buttons[i]=os::PAD_X;
    else if (text[i*2]=='y') buttons[i]=os::PAD_Y;
    else return {};
  }
  return buttons;
}

inline std::optional<Windows> parse(std::string_view text) {
  const auto pos = text.find(',');
  if (pos == text.npos) return {};
  const auto number = [](std::string_view s) -> unsigned {
    if (s == "10") return 10;
    return s.size() == 1 && s[0] >= '0' && s[0] <= '9' ? unsigned(s[0]-'0') : 11;
  };
  Windows w{number(text.substr(0, pos)), number(text.substr(pos+1))};
  if (w[0] > 10 || w[1] > 10) return {};
  return w;
}

struct Actor {
  uint32_t entry{}, handle{}, kind{}, status{}, motion{}, clock{}, previous{}, offset{}, rate{};
  bool operator==(const Actor&) const = default;
};
using Actors = std::array<Actor, PLAYERS>;
// A missing seat is an observed vacancy. A missing sample means the
// registry could not establish ownership at all. Handle zero is valid.
using ActiveActors = std::array<std::optional<Actor>, PLAYERS>;
// Read the same bounded ownership view for opted-in local controls before step().
std::optional<ActiveActors> offline_actors();

// Link's seven-frame US v304 animation at a six-tick Legacy startup
// accumulates to the float immediately below 7. At the last pre-takeoff
// sample advance the clock one representable value, just enough for the
// next native increment to reach 7. No timing tolerance on other actions.
inline bool short_of_takeoff(const Actor& a) {
  return a.kind == 5 && a.status == 10 && a.motion == 24 && a.offset == 0 &&
         a.rate == 0x3f955555u && a.previous == 0x40955555u && a.clock == 0x40baaaaau;
}

// The two clocks must be adjacent samples from the installed motion.
// Elapsed is zero after the contact step. A press read now is for the
// NEXT step. Never derive an L-cancel decision from these observations.
struct Timing {
  uint32_t kind, motion, rate, ticks;
};
inline unsigned early(const Actor& a, std::span<const Timing> extra = {}) {
  if (a.status != 24 || a.offset != 0) return 0;
  // Use the installed rate, including the shorter auto-landing animation.
  // Recognize only pairs measured with actual first-action input probes.
  unsigned ticks = 0;
  if (a.motion == 109) {
    if (a.kind == 11) ticks = a.rate == 0x3fcb2cb3u ? 14 : a.rate == 0x404b2cb3u ? 7 : 0;
    if (a.kind == 23) ticks = a.rate == 0x3fcf684cu ? 16 : a.rate == 0x404f684cu ? 8 : 0;
  } else if ((a.kind == 11 || a.kind == 23) && a.motion >= 110 && a.motion <= 113) {
    for (const auto& row : extra) {
      if (a.kind != row.kind || a.motion != row.motion || a.rate != row.rate) continue;
      if (ticks || row.ticks < 2 || row.ticks > 96 || !a.rate || a.rate >= 0x7f800000u) return 0;
      ticks = row.ticks;
    }
  }
  if (!ticks) return 0;
  float clock = 0, previous = 0;
  for (unsigned age = 1; age < ticks; ++age) {
    if (std::bit_cast<uint32_t>(clock) == a.clock &&
        std::bit_cast<uint32_t>(previous) == a.previous)
      return ticks-age;
    previous = clock;
    clock += std::bit_cast<float>(a.rate);
  }
  return 0;
}

struct Seat {
  uint32_t raw{}, held{}, owner{};
  os::PadKind device = os::PadKind::None;
  bool operator==(const Seat&) const = default;
};
inline constexpr bool supported_pair(os::PadKind first, os::PadKind second) {
  using Kind = os::PadKind;
  return (second == Kind::Pro && (first == Kind::GamePad || first == Kind::Pro)) ||
         (first == Kind::GameCube && second == Kind::GameCube);
}
struct History {
  std::array<Seat,PLAYERS> seats{};
  bool operator==(const History&) const = default;

  // An inconclusive read or live replacement keeps a rejected edge
  // consumed until release, even across a confirmed vacancy.
  template<class Sample>
  Pads filter(const Pads& input, Windows windows, Sample sample,
              JumpButtons buttons=default_buttons, std::span<const Timing> extra={}) {
    const auto first = input.player[0].kind, second = input.player[1].kind;
    Pads result = input;
    std::optional<ActiveActors> actors;
    if (supported_pair(first, second) &&
        ((input.player[0].buttons & buttons[0]) || (input.player[1].buttons & buttons[1]))) {
      // Accept the strict pair used by comparison tools as well as
      // explicitly occupied seats from the offline driver.
      // Callers such as the tag menu can supply the strict pair directly.
      if (const auto observed = std::optional{sample()}) {
        auto& active = actors.emplace();
        for (unsigned i = 0; i < PLAYERS; ++i) active[i] = (*observed)[i];
      }
    }
    for (unsigned i = 0; i < PLAYERS; ++i) {
      auto& seat = seats[i];
      const auto device = input.player[i].kind;
      if (seat.device != device) seat = {};
      const auto button = input.player[i].buttons & buttons[i];
      if (!button || device == os::PadKind::None) { seat = {}; continue; }
      if (!actors) {
        // Losing the other seat or missing one sample cannot turn an
        // already consumed press into a new edge for this controller.
        seat.raw = button;
        seat.device = device;
        result.player[i].buttons &= ~seat.held;
        continue;
      }
      if (!(*actors)[i]) {
        // Dropping a masked hold on stock loss would synthesize a press.
        // Only forget the owner. Pass new presses through while vacant.
        seat = {button, seat.held, 0, device};
        result.player[i].buttons &= ~seat.held;
        continue;
      }
      const Actor& a = *(*actors)[i];
      if (!seat.raw && windows[i] < 10 && early(a,extra) > windows[i]) seat.held = button;
      seat.device = device;
      seat.raw = button;
      seat.owner = a.handle;
      result.player[i].buttons &= ~seat.held;
    }
    return result;
  }
};

// Called once after boot before taking any snapshots. Fail closed on
// incompatible profiles, partial installs or a configuration change.
bool enable(Windows);
bool enable(Windows, JumpButtons);
// Explicit standalone directional windows. Per-seat landing rules select
// their own scope. This setting is immutable after the first capture.
bool enable_offline(Windows, JumpButtons, bool aerial_window);
bool calibrated_windows();
History history();
// Practice can adjust one seat between steps while its chosen button is up.
// The new value takes effect at the next step and rewinds with the world.
bool adjust(unsigned seat, unsigned ticks);
std::optional<Windows> configured();
}  // namespace driver::landing
