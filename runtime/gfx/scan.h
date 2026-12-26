// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace os {
// For a TO_SCREEN mark with no explicit source, read the current direct scan
// surface. Returns the same nine fields as GX2CopyColorBufferToScanBuffer.
bool active_scan(uint32_t target, uint32_t (&fields)[9]);
}
