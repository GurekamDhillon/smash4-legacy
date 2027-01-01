// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../net/rollback_session.h"
#include "../runtime/driver/driver.h"
#ifdef S4_DIRECT_TITLE
#include "../net/input_delay.h"
#endif

namespace launcher {
struct Simulation {
#ifdef S4_DIRECT_TITLE
    const char* game_root = nullptr;
    bool full_ticks = false;
    bool gesture_probe = false;
    uint16_t delay_ms = 0;
#endif
    const char* image = nullptr;
    const char* script = nullptr;
    uint16_t frames = 0, games = 0;
    int xinput_port = -1; // zero-based physical port, never the network slot
    bool stress = false, synthetic_pads = false;
    bool overlap_input = false;
    bool prepare(mu_net::SessionDescriptor&, int slot);
    int check_input(const mu_net::SessionDescriptor&) const;
    int run(mu_net::RollbackSession&, mu_net::PeerConnector&, mu_net::FaultLink&,
#ifdef S4_DIRECT_TITLE
            const mu_net::InputDelay&, bool loopback,
#endif
            int slot,
            mu_net::GameplayProfile) const;
private:
    std::vector<os::Pad> local;
};
} // namespace launcher
