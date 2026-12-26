// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pad_wire.h"
#include "../runtime/driver/driver.h"
#include <cmath>

namespace host::pad_wire {
static_assert(uint32_t(os::PadKind::GameCube) == 3 && os::PAD_STICK_R == (1u << 16));

// Use the exact same quantized value for local simulation and remote play.
inline bool pack(const os::Pad& p, Bytes& bytes) {
    Values v{uint32_t(p.kind), p.buttons};
    const float axes[] = {p.left_x, p.left_y, p.right_x, p.right_y};
    const float triggers[] = {p.left_trigger, p.right_trigger};
    for (int i = 0; i < 4; ++i) {
        if (!(axes[i] >= -1 && axes[i] <= 1)) return false;
        v.axes[i] = int(std::lround(axes[i] * 100));
    }
    for (int i = 0; i < 2; ++i) {
        if (!(triggers[i] >= 0 && triggers[i] <= 1)) return false;
        v.triggers[i] = int(std::lround(triggers[i] * 100));
    }
    return encode(v, bytes);
}
inline bool unpack(const Bytes& bytes, os::Pad& p) {
    Values v;
    if (!decode(bytes.data(), v)) return false;
    p = {os::PadKind(v.kind), v.buttons, v.axes[0] / 100.0f, v.axes[1] / 100.0f,
         v.axes[2] / 100.0f, v.axes[3] / 100.0f, v.triggers[0] / 100.0f, v.triggers[1] / 100.0f};
    return true;
}
} // namespace host::pad_wire
