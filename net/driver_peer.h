// SPDX-License-Identifier: GPL-3.0-or-later
// One simulation thread per process. Local input and received packets enter
// InputTransport first. Advance once per tick, even while waiting for a peer.
#pragma once
#include "input_transport.h"
#include "../host/driver_pad.h"
#include "../host/graphics_restore.h"
#include "../host/subframe.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>

namespace s4net {
using host::pad_wire::Bytes;
constexpr int horizon = 7;
static_assert(driver::MOST_CAPTURES > horizon);

struct Counters {
    int rewinds = 0, replayed = 0, largest = 0, stalls = 0, early = 0, speculative = 0;
    // Unlike early/speculative (work including replays), score each prediction once
    // when authoritative. Compare full pad bytes against repeating the last commit
    // available at first use, or unplugged if no remote frame had arrived yet.
    int first_predictions = 0, first_early = 0, prediction_matches = 0, repeat_matches = 0;
    int rescued = 0, introduced = 0, both_missed = 0;
    int captures = 0, followed = 0, redrawn = 0;
};

enum class LateHints { Immediate, CoalesceLeftStick, CoalesceOldDrift };
enum class LocalInput { Open, Finished };
class DriverPeer {
public:
    explicit DriverPeer(int slot, uint64_t start_frame = 0, LateHints policy = LateHints::Immediate)
        : local(slot), origin(start_frame), hints(policy) {}
    int confirmed() const { return final; }
    const Counters& counts() const { return stats; }

    // Bind once before simulation. The host owns this pair for the entire match.
    template<class Bridge, std::size_t Capacity>
    bool bind_graphics(host::GraphicsRestore<Bridge, Capacity>& pair) {
        if (head || graphics || (local != 0 && local != 1) ||
            origin > UINT64_MAX - mu_net::kGameFrameSpan || driver::frame() != origin || !pair.claim()) return false;
        using Owner = host::GraphicsRestore<Bridge, Capacity>;
        graphics = &pair;
        save_graphics = [](void* p, uint64_t n) { return static_cast<Owner*>(p)->capture(n); };
        restore_graphics = [](void* p, uint64_t n) { return static_cast<Owner*>(p)->restore(n); };
        draw_step = [](void* p, const driver::Pads& pads, bool hidden) {
            return static_cast<Owner*>(p)->step(pads, hidden);
        };
        redraw = [](void* p) { return static_cast<Owner*>(p)->needs_redraw(); };
        return true;
    }

    // Wire frame n starts at driver frame origin+n-1. A sample may correct a prediction,
    // but cannot release a single frame to the confirmed-output consumer.
    template<class Begin, class Observe, class Confirm, class Rebuild = std::nullptr_t,
             class Mark = std::nullptr_t>
    bool tick(mu_net::InputTransport& link, Begin begin, Observe observe, Confirm confirm, Rebuild rebuild = nullptr,
              Mark mark = nullptr, LocalInput input = LocalInput::Open) {
        if ((local != 0 && local != 1) || origin > UINT64_MAX - mu_net::kGameFrameSpan ||
            driver::frame() != origin + head || (graphics && redraw(graphics)) ||
            link.remote_latest() < final || link.local_latest() < head ||
            link.local_latest() - final > mu_net::kMaxCommitHistory ||
            link.stats().conflicts || link.stats().gaps) return false;

        const int target = std::min({head + 1, link.local_latest(), link.remote_latest() + horizon});
        // With local input queued, only a full prediction window can block
        // the next step. Since head - final <= horizon, the remote commit
        // is still at final. Retain hint revisions for the first unblocked
        // step. A final drain (nothing queued) must still reconcile commits.
        if (target == head && head < link.local_latest()) {
            ++stats.stalls;
            return true;
        }
        int first = final + 1;
        int deferred = 0;
        for (; first <= head; ++first) {
            // In the final confirmation drain there is no next local frame
            // to draw. Compare every new commit, but never rewind solely
            // to replace one unpublished guess with another. If any commit
            // differs, the ordinary replay still rebuilds the whole suffix.
            if (input == LocalInput::Finished && head == link.local_latest() &&
                first > link.remote_latest()) {
                first = head + 1;
                break;
            }
            Bytes remote;
            if (!prediction(link, first, remote)) return false;
            const auto& previous = used[first % used.size()];
            if (remote == previous) continue;
            if (hints != LateHints::Immediate && first > link.remote_latest() &&
                can_defer(link, first, previous, remote)) {
                if (!deferred) deferred = first;
                continue;
            }
            // Replay all outstanding differences when any correction is due.
            if (deferred) first = deferred;
            break;
        }
        const int depth = head + 1 - first;
        if (depth) {
            const auto frame = origin + (first - 1);
            // Diagnostic only. Mark 0 starts a full rewind, 1 is restored,
            // 2..8 include completed replay frames through the previous head.
            if constexpr (!std::is_same_v<Mark, std::nullptr_t>)
                if (depth == horizon) mark(0);
            if (depth > horizon ||
                !(graphics ? restore_graphics(graphics, frame) : driver::restore(frame))) return false;
            if constexpr (!std::is_same_v<Mark, std::nullptr_t>)
                if (depth == horizon) mark(1);
            ++stats.rewinds;
            stats.replayed += depth;
            stats.largest = std::max(stats.largest, depth);
        }
        // The transport is stable during a simulation tick. The first
        // possible correction next tick starts after this commit frontier.
        const int through = std::min(target, link.remote_latest());
        for (int n = first; n <= target; ++n) {
            Bytes own, remote;
            bool early = false;
            driver::Pads pads{};
            if (!link.local_pad(n, own.data()) || !prediction(link, n, remote, &early) ||
                !host::pad_wire::unpack(own, pads.player[local]) ||
                !host::pad_wire::unpack(remote, pads.player[1 - local])) return false;
            if (early) ++stats.early;
            if (n > link.remote_latest()) ++stats.speculative;
            if (n > head && n > link.remote_latest()) {
                auto& sample = initial[n % initial.size()];
                sample = {remote, {}, early};
                if (link.remote_latest()) link.remote_pad(link.remote_latest(), sample.repeat.data());
            }
            used[n % used.size()] = remote;
            if (hints != LateHints::Immediate)
                used_target[n % used.size()] = early ? link.samples().best(n,link.remote_latest())->target : 0;
            // In a fully confirmed run neither player can revise these pads.
            // Pair adjacent forward steps so dirty pages accumulate for at
            // most two such steps. Never pair across a speculative boundary,
            // a replay or the first forward step after a correction.
            const bool steady = head == final && n <= through;
            const bool skip = steady && pair_ready;
            pair_ready = steady && !skip;
            // restore() retained the first checkpoint. Within an authoritative
            // replay prefix no intermediate state can be requested again.
            // All frames still run begin/step/observe and confirm in order.
            // The renderer can need the preceding moment to rebuild a
            // carried picture. Keep the last commit's start, the first
            // revisable frame's start, and every speculative checkpoint.
            const bool save = graphics ? (!depth || (n != first && n >= through))
                                       : (!skip && (!depth || (n != first && (n > through || n > head))));
            if (save) {
                if (graphics) {
                    if (!save_graphics(graphics, origin + (n - 1))) return false;
                } else driver::capture();
                ++stats.captures;
            }
            // A failed host binding must stop before a guest step, output
            // recording or confirmation. Existing void hooks are infallible.
            if constexpr (std::is_same_v<decltype(begin(n, pads)), bool>) {
                if (!begin(n, pads)) return false;
            } else begin(n, pads);
            if (graphics) {
                if (!draw_step(graphics, pads, n < target)) return false;
                stats.followed += n < target;
            } else if (driver::step(pads) != driver::Step::Done) return false;
            if (driver::frame() != origin + n) return false;
            observe(n);
            if constexpr (!std::is_same_v<Mark, std::nullptr_t>)
                if (depth == horizon && n <= head) mark(n - first + 2);
        }
        if (graphics && redraw(graphics)) {
            // Reconstruct a carried surface once, including its predecessor
            // when available. This pass must never touch the commit cursor,
            // input history or player-facing audio/feedback queues.
            if constexpr (std::is_same_v<Rebuild, std::nullptr_t>) {
                return false;
            } else {
                const int start = std::max(1, first - 1);
                // A pause can sample the missing surface one tick later.
                if (first > target || !restore_graphics(graphics, origin + (start - 1))) return false;
                for (int n = start; n <= target; ++n) {
                    if (n != start && n >= through) {
                        if (!save_graphics(graphics, origin + (n - 1))) return false;
                        ++stats.captures;
                    }
                    if (!rebuild(n, [&](const driver::Pads& pads) {
                        return draw_step(graphics, pads, false) && driver::frame() == origin + n;
                    })) return false;
                    ++stats.redrawn;
                }
                if (redraw(graphics)) return false;
            }
        }
        const int old_head = head;
        head = target;
        while (final < through) {
            ++final;
            // Only frames outstanding before this tick were ever speculative.
            // used now contains their authoritative input, even if no replay ran.
            if (final <= old_head) {
                const auto& sample = initial[final % initial.size()];
                const auto& actual = used[final % used.size()];
                const bool match = sample.guess == actual, repeat = sample.repeat == actual;
                ++stats.first_predictions;
                stats.first_early += sample.early;
                stats.prediction_matches += match;
                stats.repeat_matches += repeat;
                stats.rescued += match && !repeat;
                stats.introduced += !match && repeat;
                stats.both_missed += !match && !repeat;
            }
            confirm(final);
        }
        link.set_floor(final);
        link.drop_samples_through(link.remote_latest());
        return head - final <= horizon;
    }

private:
    // Experiment only: avoid undoing several ticks for a speculative stick
    // position alone. Never defer a correction to an already applied exact hint,
    // an edge on another channel, a withdrawal, or an authoritative change.
    bool can_defer(const mu_net::InputTransport& link, int n, const Bytes& before, const Bytes& after) const {
        const auto* hint = link.samples().best(n, link.remote_latest());
        Bytes held{};
        if (!hint || used_target[n % used.size()] == n ||
            !link.remote_pad(link.remote_latest(),held.data()) || before != held) return false;
        host::pad_wire::Values a{}, b{};
        if (!host::pad_wire::decode(before.data(), a) || !host::pad_wire::decode(after.data(), b)) return false;
        // Opt-in: the original hint target (including its held tail) would
        // cost at least four replay steps. Only postpone tiny same-direction
        // drift. Never postpone changing an outstanding hint or crossing
        // a threshold, including after a harmful sample.
        if (hints == LateHints::CoalesceOldDrift) {
            if (used_target[n % used.size()] > link.remote_latest() ||
                head - hint->target + 1 < 4 || host::subframe::crossed(a,b)) return false;
            for (int i = 0; i < 2; ++i)
                if (a.axes[i] != b.axes[i] &&
                    (a.axes[i]*b.axes[i] <= 0 || std::abs(a.axes[i]-b.axes[i]) > 2)) return false;
        }
        // On a reliable stream, coalesce one step of drift only within a
        // decision band. A one-step release can change the jump itself.
        if (hints == LateHints::CoalesceLeftStick && !link.samples().recent_harm() &&
            (std::abs(a.axes[0]-b.axes[0]) > 1 || std::abs(a.axes[1]-b.axes[1]) > 1 ||
             host::subframe::crossed(a,b))) return false;
        a.axes[0] = b.axes[0];
        a.axes[1] = b.axes[1];
        return a == b;
    }
    static bool prediction(const mu_net::InputTransport& link, int n, Bytes& pad, bool* early = nullptr) {
        const auto latest = link.remote_latest();
        if (n <= latest) return link.remote_pad(n, pad.data());
        if (const auto* sample = link.samples().best(n, latest)) {
            std::memcpy(pad.data(), sample->pad, pad.size());
            if (early) *early = true;
            return true;
        }
        if (latest) return link.remote_pad(latest, pad.data());
        pad.fill(0);
        return true;
    }
    int local, head = 0, final = 0;
    uint64_t origin;
    LateHints hints;
    bool pair_ready = false;
    void* graphics = nullptr;
    bool (*save_graphics)(void*, uint64_t) = nullptr;
    bool (*restore_graphics)(void*, uint64_t) = nullptr;
    bool (*draw_step)(void*, const driver::Pads&, bool) = nullptr;
    bool (*redraw)(void*) = nullptr;
    struct FirstUse { Bytes guess{}, repeat{}; bool early = false; };
    std::array<FirstUse, horizon + 1> initial{};
    std::array<Bytes, horizon + 1> used{};
    std::array<int, horizon + 1> used_target{};
    Counters stats{};
};
} // namespace s4net
