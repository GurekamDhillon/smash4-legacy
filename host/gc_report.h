// SPDX-License-Identifier: GPL-3.0-or-later
// Read one 0x21 GameCube adapter report, using the same button layout as
// Melee Unlocked gc_adapter.cpp at a5a891ee. No USB handle or device claim.
#pragma once
#include "../runtime/os/os.h"
#include <algorithm>
#include <array>
#include <cstddef>

namespace host {
struct AdapterCalibration {
    // Caller supplies measured center and travel in raw adapter units.
    // Keep positive and negative travel separate for asymmetric hardware.
    std::array<uint8_t, 6> center;
    std::array<uint8_t, 4> negative;
    std::array<uint8_t, 6> positive;
};
enum class AdapterStatus { Invalid, Disconnected, Connected };

inline AdapterStatus decode_adapter(const uint8_t* report, size_t size, unsigned port,
                                    const AdapterCalibration& cal, os::Pad& result) {
    result = {};
    if (!report || size != 37 || report[0] != 0x21 || port >= 4) return AdapterStatus::Invalid;
    const auto* p = report + 1 + port * 9;
    if (!(p[0] & 0x30)) return AdapterStatus::Disconnected;
    float axes[6];
    for (size_t i = 0; i < 6; ++i) {
        if (!cal.positive[i] || (i < 4 && !cal.negative[i])) return AdapterStatus::Invalid;
        const int delta = int(p[3 + i]) - cal.center[i];
        const int travel = i < 4 && delta < 0 ? cal.negative[i] : cal.positive[i];
        axes[i] = std::clamp(float(delta) / travel, i < 4 ? -1.0f : 0.0f, 1.0f);
    }
    constexpr uint32_t button[] = {
        os::PAD_A, os::PAD_B, os::PAD_X, os::PAD_Y,
        os::PAD_LEFT, os::PAD_RIGHT, os::PAD_DOWN, os::PAD_UP,
        os::PAD_PLUS, os::PAD_ZR, os::PAD_R, os::PAD_L
    };
    uint32_t buttons = 0;
    const unsigned held = p[1] | ((p[2] & 15) << 8);
    for (int i = 0; i < 12; ++i) if (held & (1u << i)) buttons |= button[i];
    result = {os::PadKind::GameCube, buttons, axes[0], axes[1], axes[2], axes[3], axes[4], axes[5]};
    return AdapterStatus::Connected;
}
} // namespace host
