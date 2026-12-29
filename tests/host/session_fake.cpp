// SPDX-License-Identifier: GPL-3.0-or-later
// Linked only by the s4_session_fake target, which excludes the XInput library.
#include <windows.h>
#include <Xinput.h>
#include <cstdio>
#include "fixture_poll.h"

extern "C" DWORD WINAPI XInputGetState(DWORD port, XINPUT_STATE* state) noexcept {
    const unsigned reads = fixture::logical_poll;
    if (!reads) return ERROR_INVALID_DATA;
    if (port != 0 && port != 3) return ERROR_BAD_ARGUMENTS;
    if (reads == 1) std::fprintf(stderr, "test reader port %lu\n", port);
    *state = {};
    if (reads % 17 == 0) return ERROR_DEVICE_NOT_CONNECTED;
    state->Gamepad.wButtons = reads % 2 ? XINPUT_GAMEPAD_A : XINPUT_GAMEPAD_B;
    state->Gamepad.sThumbLX = port ? -20000 : 20000;
    return ERROR_SUCCESS;
}
