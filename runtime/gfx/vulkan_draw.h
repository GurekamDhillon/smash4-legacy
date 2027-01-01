// Draws on the graphics card with Vulkan. Plugs into Scanout, which decides what is drawn where.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scanout.h"
#include <string>

namespace gfx {
// nullptr when there is no usable card; why says what is missing. Name of the card: Card::fault() before the first draw.
Card* open_vulkan(std::string& why, bool check_shaders = false, bool for_window = false);
// Headless comparison only. Override the environment for this device alone.
Card* open_coverage_probe(std::string& why, bool fixed);
}  // namespace gfx
