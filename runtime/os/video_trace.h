// Optional observation of the guest decoder. No callback state belongs to a save.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace os {
inline void (*video_trace)(const char* event, double timestamp, uint32_t result) = nullptr;
}
