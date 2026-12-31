// SPDX-License-Identifier: GPL-3.0-or-later
// Run on the match owner, once per fresh device event. Never poll a device
// during replay. Timestamps are monotonic microseconds, not frame numbers.
#pragma once
#include "pad_wire.h"
#include <cstdlib>

namespace host::subframe {
using namespace pad_wire;
enum class Result { Sent, Quiet, Stale, Invalid, Unavailable };
struct Report {
    uint32_t game;
    int target; // one-based next wire frame at capture time
    uint64_t serial, us; // strictly increasing serial across ports/reconnects
};

// Notification thresholds, not gameplay dead zones. Preserve the entire
// canonical sample, including small DI adjustments and both analog triggers.
inline int band(int x, bool vertical) {
    const int a = std::abs(x);
    int b = (a >= 25) + (a >= 29) + (a >= 80);
    // MU's +/-53/80 are +/-66 at the wire's hundredth precision.
    // Report both vertical crossings even if the shield is remapped.
    if (vertical) b += (a >= 66) + (x <= -70);
    return x < 0 ? -b : b;
}
inline bool crossed(const Values& a, const Values& b) {
    if (a.kind != b.kind || a.buttons != b.buttons) return true;
    for (int i = 0; i < 4; ++i)
        if (band(a.axes[i], i % 2) != band(b.axes[i], i % 2)) return true;
    // A one-unit correction can change a floor tech (.20), run/brake
    // (.625), C-stick ledge attack (.6625) or C-stick guard roll (.70).
    // The latter is horizontal even with the stick already outside the
    // radial SDI gate. These are notification gates, not input remapping.
    if ((std::abs(a.axes[0]) >= 20) != (std::abs(b.axes[0]) >= 20) ||
        (std::abs(a.axes[0]) >= 63) != (std::abs(b.axes[0]) >= 63) ||
        (a.axes[3] >= 67) != (b.axes[3] >= 67) ||
        (std::abs(a.axes[2]) >= 70) != (std::abs(b.axes[2]) >= 70)) return true;
    // Keep MU's early +/-66 above. On the hundredth grid +67 clears
    // .6625 for tap jump, and either stick can release below .30 in squat.
    // Monitor both facings for a backward launch at signed tilt <= -.125.
    if ((a.axes[1] >= 67) != (b.axes[1] >= 67) ||
        (a.axes[1] >= 30) != (b.axes[1] >= 30) ||
        (a.axes[3] >= 30) != (b.axes[3] >= 30) ||
        (a.axes[0] >= 13) != (b.axes[0] >= 13) ||
        (a.axes[0] <= -13) != (b.axes[0] <= -13)) return true;
    // On the committed hundredth grid, -.67 is the first value below
    // -.6625 (fast fall). Shield shifts test horizontal tilt, not magnitude.
    if ((a.axes[1] <= -67) != (b.axes[1] <= -67) ||
        (std::abs(a.axes[0]) >= 70) != (std::abs(b.axes[0]) >= 70)) return true;
    for (int i = 0; i < 2; ++i) {
        // CliffWait uses a 50 degree drop boundary. Compare both possible
        // facings without needing game state or atan2 in the event thread.
        // 1.19175 and tan(50 degrees) separate the same hundredth-grid
        // points. In the steep sectors both facings agree on drop or stay.
        const auto ledge_band = [i](const Values& v) {
            const int x = v.axes[i*2], y = v.axes[i*2+1];
            if (std::abs(x) < 25 && std::abs(y) < 25) return 0;
            if (100000 * std::abs(y) > 119175 * std::abs(x)) return y > 0 ? 2 : -2;
            return x > 0 ? 1 : -1;
        };
        if (ledge_band(a) != ledge_band(b)) return true;
        // Keep the original radial edge. Damage SDI and ASDI also test
        // magnitude after zeroing each component through .28. For example,
        // (.69,.20) and (.70,.20) both clear the raw radius but only the
        // second clears the filtered one. Never modify the actual wire pad.
        auto damage_band = [i](const Values& v) {
            const int x = v.axes[i*2], y = v.axes[i*2+1];
            const int radius2 = x*x + y*y;
            if (radius2 < 4900) return 0;
            // Above unit radius the damage stick is projected before
            // applying .28 = 7/25. (99,29) -> (100,29) drops Y even
            // though both raw axes stay in their previous bands.
            if (radius2 > 10000) {
                if (std::abs(x) > 28 && 625*x*x <= 49*radius2) return 3;
                if (std::abs(y) > 28 && 625*y*y <= 49*radius2) return 4;
            }
            const int fx = std::abs(x) > 28 ? x : 0, fy = std::abs(y) > 28 ? y : 0;
            return fx*fx + fy*fy >= 4900 ? 2 : 1;
        };
        // Power-shield age starts at .25. Manual L-cancel is strictly above .30.
        if (damage_band(a) != damage_band(b) || (a.triggers[i] >= 25) != (b.triggers[i] >= 25) ||
            (a.triggers[i] > 30) != (b.triggers[i] > 30)) return true;
    }
    return false;
}

class Stream {
    uint32_t game_ = 0;
    int target_ = 0;
    uint64_t last_id_ = 0, last_us_ = 0, sent_us_ = 0;
    Values known_{};
    uint32_t committed_buttons_ = 0;
    bool edge_ = false;
    unsigned small_ = 0;
public:
    // Called after an actual commitment only. A stalled tick cannot bump
    // the target or reset the send budget. Construct a new stream per game.
    bool committed(uint32_t game, int frame, const Bytes& pad) {
        Values value;
        if (!game || (game_ && game_ != game) || frame != (target_ ? target_ : 1) ||
            frame == INT32_MAX || !decode(pad.data(), value)) return false;
        game_ = game;
        target_ = frame + 1;
        known_ = value;
        committed_buttons_ = value.buttons;
        edge_ = false;
        small_ = 0;
        return true;
    }
    template<class Send>
    Result observe(Report r, const Bytes& pad, Send send) {
        if (!game_ || r.game != game_ || r.target != target_ ||
            r.serial <= last_id_ || r.us < last_us_) return Result::Stale;
        Values next;
        if (!decode(pad.data(), next)) return Result::Invalid;
        last_id_ = r.serial;
        last_us_ = r.us;
        if (known_ == next) return Result::Quiet;
        // Edges, including releases and returns through neutral, never wait
        // for an analog timer. Small in-zone changes get a bounded cadence.
        // A one-unit change on either transverse axis can turn a fresh
        // cardinal dodge into a diagonal one or reverse a slide. Any button
        // can be remapped. Held buttons still use the regular noise filter.
        const auto sign = [](int x) { return (x > 0) - (x < 0); };
        const bool dodge = (next.buttons & ~committed_buttons_) &&
            ((std::abs(next.axes[1]) >= 25 && sign(known_.axes[0]) != sign(next.axes[0])) ||
             (std::abs(next.axes[0]) >= 25 && sign(known_.axes[1]) != sign(next.axes[1])));
        const bool edge = crossed(known_, next) || dodge;
        if (!edge) {
            bool moved = false;
            for (int i = 0; i < 4; ++i)
                moved |= next.axes[i] != known_.axes[i] &&
                         (std::abs(next.axes[i]) >= 25 || std::abs(known_.axes[i]) >= 25);
            for (int i = 0; i < 2; ++i)
                moved |= next.triggers[i] != known_.triggers[i] &&
                         (next.triggers[i] > 30 || known_.triggers[i] > 30);
            // A discrete edge buys one fast analog refinement. It cannot
            // turn a noisy neutral stick into a 500 Hz stream during a stall.
            if (!moved || (!edge_ && small_ >= 3) ||
                ((edge_ || sent_us_ || small_) && r.us - sent_us_ < (edge_ ? 2000u : 4000u)))
                return Result::Quiet;
        }
        if (!send(target_, pad)) return Result::Unavailable;
        sent_us_ = r.us;
        if (!edge && !edge_) ++small_;
        edge_ = edge;
        known_ = next;
        return Result::Sent;
    }
};
} // namespace host::subframe
