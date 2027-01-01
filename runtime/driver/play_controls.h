// SPDX-License-Identifier: GPL-3.0-or-later
// Local live controls only. Never used for recording, playback or rollback.
#pragma once
#include "landing_jump.h"
#include "../../game/presentation/options.h"
#include "input_timing.h"

namespace play {
class LocalControls {
  struct Seat {
    os::PadKind kind = os::PadKind::None;
    bool seen = false, active = false;
    uint32_t held = 0, suppressed = 0;
  };
  std::array<Seat,driver::PLAYERS> seats_{};
  presentation::MatchSettings settings_{};
  std::array<uint32_t,driver::PLAYERS> changed_{};
  LocalControls() = default;
public:
  static std::optional<LocalControls> parse(std::string_view pair) {
    static_assert(driver::PLAYERS == 2 && std::size(presentation::remappable) == 8);
    if (pair.size() != 17 || pair[8] != ',') return {};
    LocalControls controls;
    for (int i = 0; i < driver::PLAYERS; ++i) {
      const auto text = pair.substr(9*i,8);
      const auto face = text.substr(0,4);
      // An overlay may keep actors alive. Preserve confirm and cancel on
      // controls every supported pad can reach, including a GameCube pad.
      if (face.find('0') == face.npos || face.find('1') == face.npos) return {};
      for (int j = 0; j < 8; ++j) {
        if (text[j] < '0' || text[j] > '7') return {};
        const int to = text[j] - '0';
        controls.settings_.players[i].buttons[j] = uint8_t(to);
        if (to != j) controls.changed_[i] |= presentation::remappable[j];
      }
    }
    return controls;
  }

  static bool allowed(const os::Options& options, bool replay, bool check) {
    return options.legacy_profile && options.game && *options.game &&
           !options.probe_update_only && !options.partial_archives && !replay && !check;
  }

  void apply(driver::Pads& pads, const std::optional<driver::landing::ActiveActors>& actors,
             const InputTiming::Frame* samples = nullptr) {
    for (int i = 0; i < driver::PLAYERS; ++i) {
      auto& pad = pads.player[i];
      auto& seat = seats_[i];
      if (pad.kind == os::PadKind::None) {
        seat.kind = os::PadKind::None;
        pad = {};
        continue;
      }
      const bool active = actors && (*actors)[i] && (*actors)[i]->entry == unsigned(i);
      uint32_t held = pad.buttons;
      if (pad.left_trigger > 0) held |= os::PAD_L;
      if (pad.right_trigger > 0) held |= os::PAD_R;
      // Focus loss produces neutral pads without a device read. It must
      // not count as physically releasing controls held across a replug.
      if (!held && samples && !samples->reads[i]) continue;
      if (pad.kind != seat.kind) {
        // First-ever samples are live. A replacement or returning pad
        // must release each held control, including unchanged bindings.
        seat.suppressed = 0;
        if (seat.seen) for (auto button : presentation::remappable) seat.suppressed |= button;
        seat.seen = true;
      } else if (active != seat.active) {
        // A menu confirm must not become a fresh attack, or vice versa.
        seat.suppressed |= seat.held & changed_[i];
      }
      seat.suppressed &= held;
      seat.held = held;
      seat.active = active;
      seat.kind = pad.kind;
      pad.buttons &= ~seat.suppressed;
      if (seat.suppressed & os::PAD_L) pad.left_trigger = 0;
      if (seat.suppressed & os::PAD_R) pad.right_trigger = 0;
      if (active) pad = settings_.remap(i,pad);
    }
  }
};
} // namespace play
