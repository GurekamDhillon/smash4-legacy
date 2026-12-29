// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../host/xinput_provider.h"
#include "../presentation/cases.h"

namespace {
uint64_t clock_us;
unsigned calls;
DWORD status;
XINPUT_STATE snapshot;
DWORD WINAPI fake_read(DWORD physical, XINPUT_STATE* result) noexcept {
    ++calls;
    if (physical != 2) return ERROR_BAD_ARGUMENTS;
    *result = snapshot;
    return status;
}
void polling() {
    using launcher::io::Sampler;
    using launcher::io::Phase;
    using host::windows::XInputProvider;
    os::Pad pad;
    XInputProvider disabled(2, 30000, nullptr), wrong(4, 30000, fake_read);
    XInputProvider device(2, 30000, fake_read, [] { return clock_us; });
    Sampler sampler(device);
    CHECK(!disabled.sample(0, Phase::Commit, pad) && !wrong.sample(0, Phase::Commit, pad));
    CHECK(!sampler.poll(0, Phase::Revised, pad) && calls == 0);
    clock_us = 6683;
    snapshot.Gamepad.wButtons = XINPUT_GAMEPAD_A;
    snapshot.Gamepad.bLeftTrigger = 255;
    snapshot.Gamepad.sThumbLX = -32768;
    CHECK(sampler.poll(0, Phase::Early, pad) && calls == 1);
    CHECK(pad.kind == os::PadKind::Pro && pad.buttons == (os::PAD_A | os::PAD_ZL));
    CHECK(pad.left_x == -1 && pad.left_trigger == 0 && device.last_poll().capture_us == clock_us);
    clock_us = 12683;
    snapshot = {};
    CHECK(sampler.poll(0, Phase::Revised, pad) && !pad.buttons && calls == 2);
    clock_us = 16683;
    snapshot.Gamepad.wButtons = XINPUT_GAMEPAD_B;
    CHECK(sampler.poll(0, Phase::Commit, pad) && pad.buttons == os::PAD_B && calls == 3);
    CHECK(!sampler.poll(0, Phase::Commit, pad) && calls == 3);
    CHECK(sampler.revised_changes == 1 && sampler.final_changes == 1);
    clock_us += 6600;
    status = ERROR_DEVICE_NOT_CONNECTED;
    CHECK(sampler.poll(1, Phase::Early, pad) && pad.kind == os::PadKind::None);
    status = ERROR_SUCCESS;
    CHECK(sampler.poll(1, Phase::Revised, pad) && pad.kind == os::PadKind::None);
    CHECK(sampler.poll(1, Phase::Commit, pad) && pad.kind == os::PadKind::None);
    CHECK(sampler.poll(2, Phase::Commit, pad) && pad.buttons == os::PAD_B);
    status = ERROR_BAD_ARGUMENTS;
    CHECK(!sampler.poll(3, Phase::Commit, pad) && calls == 8 && sampler.commits == 3);
}

void replay_gap() {
    using launcher::io::Phase;
    using host::ControllerInput;
    const auto now = [] { return clock_us; };
    clock_us = 0;
    status = ERROR_SUCCESS;
    snapshot = {};
    snapshot.Gamepad.wButtons = XINPUT_GAMEPAD_A;
    host::windows::XInputProvider device(2, 100000, fake_read, now);
    launcher::io::Sampler sampler(device);
    os::Pad pad{};
    CHECK(sampler.poll(0, Phase::Commit, pad) && pad.buttons == os::PAD_A);
    clock_us = 6000;
    CHECK(sampler.poll(1, Phase::Early, pad));
    clock_us = 12000;
    CHECK(sampler.poll(1, Phase::Revised, pad));
    // A long replay blocks the owner, not the controller. No disconnect
    // was observed between the two successful reads.
    clock_us = 125000;
    CHECK(sampler.poll(1, Phase::Commit, pad) && pad.buttons == os::PAD_A);
    CHECK(device.last_poll().state == ControllerInput::State::Connected);
    CHECK(device.last_poll().capture_us == clock_us && sampler.final_changes == 0);
    clock_us += 250000;
    snapshot.Gamepad.wButtons = XINPUT_GAMEPAD_B;
    CHECK(sampler.poll(2, Phase::Commit, pad) && pad.buttons == os::PAD_B);
    status = ERROR_DEVICE_NOT_CONNECTED;
    CHECK(sampler.poll(3, Phase::Early, pad) && pad.kind == os::PadKind::None);
    status = ERROR_SUCCESS;
    clock_us += 250000;
    CHECK(sampler.poll(3, Phase::Commit, pad) && pad.kind == os::PadKind::None);
    CHECK(device.last_poll().state == ControllerInput::State::Disconnected);
    CHECK(sampler.poll(4, Phase::Commit, pad) && pad.buttons == os::PAD_B);
    --clock_us;
    CHECK(!sampler.poll(5, Phase::Commit, pad) && sampler.commits == 5);
}

void report_gap(host::ControllerInput::Delivery mode) {
    using launcher::io::Phase;
    using host::ControllerInput;
    clock_us = 0;
    ControllerInput source([] { return clock_us; }, mode);
    os::Pad held{os::PadKind::Pro, os::PAD_A}, pad{};
    CHECK(source.bind(2, held.kind, 100000));
    CHECK(source.report(2, 1, clock_us, held));
    CHECK(source.sample(0, Phase::Commit, pad) && pad.buttons == os::PAD_A);
    clock_us = 125000;
    CHECK(!source.report(2, 1, clock_us, held));
    CHECK(!source.report(2, 2, 1, held));
    CHECK(source.report(2, 2, clock_us, held));
    CHECK(!source.report(2, 3, clock_us - 1, held));
    CHECK(!source.report(2, 3, clock_us + 1, held));
    CHECK(source.sample(1, Phase::Commit, pad));
    if (mode == ControllerInput::Delivery::Periodic) {
        CHECK(pad.kind == os::PadKind::None);
        CHECK(source.last_poll().state == ControllerInput::State::Expired);
    } else {
        CHECK(pad.buttons == os::PAD_A);
        CHECK(source.last_poll().state == ControllerInput::State::Connected);
    }
    CHECK(source.sample(2, Phase::Commit, pad) && pad.buttons == os::PAD_A);
    clock_us += 100001;
    CHECK(source.sample(3, Phase::Commit, pad) && pad.kind == os::PadKind::None);
    CHECK(source.last_poll().state == ControllerInput::State::Expired);
}
} // namespace

int main() {
    return run_cases("host XInput", {{"injected native polls only", polling},
                                     {"held controls across replay", replay_gap},
                                     {"periodic report expiry", [] { report_gap(host::ControllerInput::Delivery::Periodic); }},
                                     {"on-demand report expiry", [] { report_gap(host::ControllerInput::Delivery::OnDemand); }}});
}
