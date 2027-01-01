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
    bool legacy_landing_pilot = false;
    uint16_t delay_ms = 0;
    // Reserve one title domain for the fixed two-seat Legacy experiment.
    // Reject all optional assists and nonzero buffers before mounting.
    static constexpr uint32_t landing_domain = 0x58000000u;
    bool accepts_title(const mu_net::SessionDescriptor& d) const {
        if (games != 1 || synthetic_pads || delay_ms > 120 || delay_ms % 40) return false;
        if (!legacy_landing_pilot) return d.profile == mu_net::GameplayProfile::Vanilla;
#if defined(S4_TITLE_CPU) || defined(S4_TITLE_OUTPUT_TEST)
        return false;
#else
        return d.profile == mu_net::GameplayProfile::Legacy && script && xinput_port < 0 &&
               !stress && !gesture_probe && !d.manual_l_cancel && !d.cancel_switches &&
               !d.action_buffer[0] && !d.action_buffer[1] && !d.input_delay;
#endif
    }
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
