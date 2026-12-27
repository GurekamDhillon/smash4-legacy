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
} // namespace

int main() {
    return run_cases("host XInput", {{"injected native polls only", polling}});
}
