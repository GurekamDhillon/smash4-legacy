// SPDX-License-Identifier: GPL-3.0-or-later
// Scripted, local CPU diagnostics only. Never publish speculative pixels or
// retain a list of GX2 commands for later use against different guest memory.
#pragma once
#include "../net/driver_match.h"
#include "../runtime/gfx/draw_bridge.h"
#include "monocypher.h"
#include <array>
#include <cstdio>
#include <ostream>

namespace launcher::title {
class CpuOutput {
    gfx::DrawBridge bridge;
    host::GraphicsRestore<gfx::DrawBridge> pair{bridge};
    uint64_t head = 0, scan_swaps = 0;
    int replayed = 0, last_swap = 0;
    uint32_t pictures = 0, width = 0, height = 0;
    bool fresh = false;
    std::array<uint8_t, 32> pixels{};

    bool clean() const {
        return bridge.rollback_attached() && !pair.needs_redraw() &&
               !bridge.first_unrendered() && bridge.draws() == bridge.rendered() &&
               !bridge.approximate_draws() && !bridge.draws_left_out() &&
               bridge.left_out().empty() && bridge.scan().assumed().empty();
    }
public:
    bool attach(s4net::DriverMatch& match) {
        // Keep the original driver's digest directly below the bridge.
        // No card, keep_going, second sink or second capture owner.
        return !driver::frame() && bridge.attach() && match.bind_graphics(pair) && clean();
    }
    void confirm(const s4net::Completed& f) {
        // One call to advance may finalize several earlier frames here.
        if (f.pictures > pictures) last_swap = f.number;
        pictures = f.pictures;
    }
    bool after_advance(const s4net::DriverMatch& match) {
        if (!clean()) return false;
        // Scanout keeps the old front image across a restore. A correction
        // without a replacement SWAP cannot validate that image. Idle
        // confirmation polls do not invalidate the last simulated tick.
        if (head != driver::frame() || replayed != match.counts().replayed) {
            head = driver::frame();
            replayed = match.counts().replayed;
            const auto swaps = bridge.scan().swaps();
            fresh = swaps > scan_swaps;
            scan_swaps = swaps;
        }
        return true;
    }
    bool finish(const s4net::DriverMatch& match, int frames) {
        if (!clean() || !match.synced() || match.confirmed() != frames ||
            head != uint64_t(frames) || !fresh || last_swap != frames ||
            pictures != driver::pictures() || !match.counts().captures) return false;
        const auto* tv = bridge.presented(1);
#ifdef S4_TITLE_OUTPUT_TEST
        // tests/driver/guest.c emits alpha state and one SWAP per tick,
        // with neither draws nor a screen copy. Hidden steps skip SWAP.
        const auto& r = match.counts();
        return !tv && !bridge.draws() && pictures == uint32_t(frames) &&
               scan_swaps == uint64_t(frames + r.replayed + r.redrawn - r.followed);
#else
        if (!tv || !bridge.rendered() || !tv->width || !tv->height ||
            tv->rgba.size() != uint64_t(tv->width) * tv->height) return false;
        width = tv->width;
        height = tv->height;
        // Same host, two local processes. Only a digest leaves this process.
        crypto_blake2b(pixels.data(), pixels.size(),
                       reinterpret_cast<const uint8_t*>(tv->rgba.data()),
                       tv->rgba.size() * sizeof(tv->rgba[0]));
        return true;
#endif
    }
    void diagnose(const s4net::DriverMatch& match) const {
        std::fprintf(stderr, "S4_CPU frame=%llu confirmed=%d last_swap=%d fresh=%d "
                     "attached=%d redraw=%d stream=%d render=%d unrendered=%d "
                     "omissions=%zu assumptions=%zu approximate=%llu\n",
                     static_cast<unsigned long long>(driver::frame()), match.confirmed(), last_swap,
                     int(fresh), int(bridge.rollback_attached()), int(pair.needs_redraw()),
                     int(bridge.stream_error() != nullptr), int(bridge.render_error() != nullptr),
                     bridge.first_unrendered() ? int(*bridge.first_unrendered()) : -1,
                     bridge.left_out().size(), bridge.scan().assumed().size(),
                     static_cast<unsigned long long>(bridge.approximate_draws()));
    }
    void describe(std::ostream& out, const s4net::Counters& r) const {
        // Actual work includes discarded revisions. These counters are
        // distinct from the confirmed guest swap count and window presents.
        out << ",\"cpu\":{\"captures\":" << r.captures << ",\"followed\":" << r.followed
            << ",\"redrawn\":" << r.redrawn << ",\"scan_swaps\":" << scan_swaps
            << ",\"draws\":" << bridge.draws() << ",\"rendered\":" << bridge.rendered()
            << ",\"last_swap_frame\":" << last_swap << ",\"width\":" << width
            << ",\"height\":" << height << ",\"tv_digest\":";
        if (width) out << '"' << mu_net::to_hex(pixels.data(), pixels.size()) << '"';
        else out << "null";
        out << '}';
    }
};
} // namespace launcher::title
