// SPDX-License-Identifier: GPL-3.0-or-later
// One owner per successful driver::start, on the simulation thread. Construct
// a new instance on rematch. Route ALL captures and restores through it.
#pragma once
#include "../runtime/driver/driver.h"
#include <array>
#include <cstddef>
#include <deque>
#include <type_traits>
#include <utility>

namespace host {
// Bridge is gfx::DrawBridge or a test double. The host attaches the bridge
// after driver startup and keeps it attached for the entire match.
template<class Bridge, std::size_t Capacity = 256>
class GraphicsRestore {
    static_assert(Capacity > 0);
    using Scan = std::remove_cvref_t<decltype(std::declval<Bridge&>().scan())>;
    using Range = typename Scan::Range;
    struct Entry {
        uint64_t frame;
        typename Bridge::Moment moment;
    };
    Bridge& bridge;
    std::deque<Entry> history;
    std::array<Range, Capacity> ranges;
    std::size_t count = 0;
    uint64_t carried = 0;
    bool failed = false, full = false, watching = false, claimed = false;
    bool attached_for_replay() const {
        if constexpr (requires { bridge.rollback_attached(); }) return bridge.rollback_attached();
        else return bridge.attached();
    }
    bool bridge_failed() const {
        if constexpr (requires { bridge.attached(); }) {
            if (claimed && !attached_for_replay()) return true;
        }
        return bridge.stream_error() || bridge.render_error();
    }

    static void collect(void* user, uint32_t at, uint32_t bytes) noexcept {
        auto& self = *static_cast<GraphicsRestore*>(user);
        constexpr uint32_t mask = (1u << ppc::PAGE_SHIFT) - 1;
        // Never pass a partial list to the graphics cache.
        if (self.full) return;
        if (self.count == Capacity || !bytes || ((at | bytes) & mask) || at > UINT32_MAX - bytes) {
            self.full = true;
            return;
        }
        self.ranges[self.count++] = {at, bytes};
    }
    bool stop() noexcept {
        failed = true;
        history.clear();
        return false;
    }
public:
    explicit GraphicsRestore(Bridge& b) : bridge(b) {}
    GraphicsRestore(const GraphicsRestore&) = delete;
    GraphicsRestore& operator=(const GraphicsRestore&) = delete;

    bool claim() {
        if (claimed || !history.empty() || !attached_for_replay() || needs_redraw()) return false;
        claimed = true;
        return true;
    }

    // Only the hidden frames of a correction may omit drawing. Even the
    // final submit can fail, so validate the sink before publishing anything.
    bool step(const driver::Pads& pads, bool hidden) {
        if (!claimed || failed || bridge_failed() || !bridge.hidden_replay(hidden)) return stop();
        try {
            const auto result = driver::step(pads);
            if (!bridge.hidden_replay(false) || result != driver::Step::Done || bridge_failed()) return stop();
            return true;
        } catch (...) {
            bridge.hidden_replay(false);
            return stop();
        }
    }

    // Use absolute driver frames (wire n starts at origin + n - 1).
    bool capture(uint64_t frame) {
        if (failed || frame == UINT64_MAX || frame != driver::frame() ||
            (!history.empty() && history.back().frame > frame)) return false;
        try {
            if (bridge_failed()) return stop();
            if (!history.empty() && history.back().frame == frame) history.pop_back();
            if (history.size() == driver::MOST_CAPTURES) history.pop_front();
            history.emplace_back(frame, bridge.moment());
            driver::capture();
            return true;
        } catch (...) {
            return stop();
        }
    }

    // False means do not draw or present. A rejected lookup changes neither
    // owner. Any failure after entering the driver ends this pair's lifetime.
    bool restore(uint64_t frame) {
        if (failed || history.empty() || frame > driver::frame() ||
            history.back().frame > driver::frame()) return false;
        std::size_t index = history.size();
        while (index && history[index-1].frame > frame) --index;
        if (!index || history[index-1].frame != frame) return false;
        count = 0;
        full = false;
        try {
            if (bridge_failed()) return stop();
            if (!driver::restore(frame, collect, this) || driver::frame() != frame) return stop();
            while (history.size() > index) history.pop_back();
            const auto& moment = history.back().moment;
            if (full) bridge.back_to(moment);
            else bridge.back_to(moment, ranges.data(), count);
            if (bridge_failed()) return stop();
            carried = bridge.scan().carried();
            watching = true;
            return true;
        } catch (...) {
            return stop();
        }
    }

    // After replay, a carried picture requires restoring one frame earlier
    // and submitting every draw (runtime/gfx/HOST.md). Keep that predecessor.
    bool needs_redraw() const {
        return failed || bridge_failed() || (watching && bridge.scan().carried() != carried);
    }
};
} // namespace host
