// SPDX-License-Identifier: GPL-3.0-or-later
// Windows only. No hardware discovery, watcher or reads at construction.
#pragma once
#include "controller_input.h"
#include "windows_devices.h"
#ifdef S4_FIXTURE_SHA512
#include "../tests/host/fixture_poll.h"
#endif

namespace host::windows {
// Construct only for a selected local port. Pass &XInputGetState explicitly
// for live input. Supply a fake query function in headless tests.
class XInputProvider final : public launcher::io::InputProvider {
    ControllerInput source;
    ControllerInput::Clock now;
    decltype(&XInputGetState) query;
    unsigned physical;
    uint64_t serial = 0;
    bool bound;
public:
    XInputProvider(unsigned port, uint64_t timeout_us, decltype(&XInputGetState) get,
                   ControllerInput::Clock clock = ControllerInput::now_us)
        : source(clock, ControllerInput::Delivery::OnDemand), now(clock), query(get), physical(port),
          bound(query && source.bind(port, os::PadKind::Pro, timeout_us)) {}

    bool sample(int frame, launcher::io::Phase phase, os::Pad& result) override {
        if (!bound || frame < 0) return false;
        os::Pad pad{};
#ifdef S4_FIXTURE_SHA512
        // The first read commits frame 0. The next frame has early,
        // revised (possibly refreshed) and final reads, in that order.
        using Phase = launcher::io::Phase;
        fixture::logical_poll = 3u * unsigned(frame) + 1u -
            (phase == Phase::Early ? 2u : phase == Phase::Revised ? 1u : 0u);
#endif
        const DWORD status = read_pad(physical, pad, query);
        // XInput gives us a snapshot, not the time the button changed. The
        // capture stamp is host read completion. dwPacketNumber can repeat.
        const auto stamp = now();
        ++serial;
        if (status == ERROR_SUCCESS) {
            if (!source.report(physical, serial, stamp, pad)) return false;
        } else if (status == ERROR_DEVICE_NOT_CONNECTED) {
            if (!source.disconnect(physical, serial, stamp)) return false;
        } else {
            return false;
        }
        return source.sample(frame, phase, result);
    }
    ControllerInput::Poll last_poll() const { return source.last_poll(); }
};
} // namespace host::windows
