// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The synthetic Windows peer and its injected XInput function share this
// clock. A stalled target can be read repeatedly by different threads.
// Each read stamps its own thread before calling the function synchronously.
namespace fixture {
inline thread_local unsigned logical_poll = 0;
}
