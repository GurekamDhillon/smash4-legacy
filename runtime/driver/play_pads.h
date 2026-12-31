// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "driver.h"
#include "input_timing.h"
#include <chrono>

namespace play {
// XInput identifies a port, not the physical device occupying it. Keep each
// surviving port on its guest channel even when a lower port comes online.
template<unsigned Ports>
class PadSlots {
  using Clock = std::chrono::steady_clock;
  struct Slot {
    unsigned port = Ports;
    os::PadKind kind = os::PadKind::None;
  } slots_[driver::PLAYERS]{};
  Clock::time_point again_[Ports]{};
  bool using_keyboard_ = true;

public:
  template<class Read, class Keyboard>
  driver::Pads poll(bool focused, Clock::time_point now, Read read, Keyboard keyboard,
                    InputTiming::Frame* timing = nullptr) {
    driver::Pads out{};
    if (timing) *timing = {};
    if (!focused) {
      // Release all controls without manufacturing disconnects while tabbed out.
      for (int i = 0; i < driver::PLAYERS; ++i) out.player[i].kind = slots_[i].kind;
      if (using_keyboard_) out.player[0].kind = os::PadKind::Pro;
      return out;
    }
    int count = 0;
    auto try_port = [&](int i, unsigned port) {
      if (now < again_[port]) return;
      os::Pad pad{};
      if (!read(port, pad)) {
        again_[port] = now + std::chrono::seconds(2);
        return;
      }
      if (timing) timing->reads[i] = InputTiming::Read{Clock::now(), false, false, port};
      slots_[i] = {port, pad.kind};
      out.player[i] = pad;
      ++count;
    };
    // Give returning ports first refusal on their previous slot, then fill
    // vacancies. Stop probing once both slots have controllers.
    for (int i = 0; i < driver::PLAYERS; ++i) {
      slots_[i].kind = os::PadKind::None;
      if (slots_[i].port != Ports) try_port(i, slots_[i].port);
    }
    for (unsigned port = 0; port < Ports && count < driver::PLAYERS; ++port) {
      bool assigned = false;
      for (const auto& slot : slots_) if (slot.port == port) assigned = true;
      if (assigned) continue;
      for (int i = 0; i < driver::PLAYERS; ++i)
        if (slots_[i].kind == os::PadKind::None) {
          try_port(i, port);
          break;
        }
    }
    using_keyboard_ = count == 0;
    if (using_keyboard_) {
      out.player[0] = keyboard();
      if (timing) timing->reads[0] = InputTiming::Read{Clock::now(), true};
    }
    return out;
  }
};
}  // namespace play
