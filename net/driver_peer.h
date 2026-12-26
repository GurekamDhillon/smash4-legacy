// SPDX-License-Identifier: GPL-3.0-or-later
// One simulation thread per process. Local input and received packets enter
// InputTransport first. Advance once per tick, even while waiting for a peer.
#pragma once
#include "input_transport.h"
#include "../host/driver_pad.h"
#include <algorithm>
#include <array>
#include <cstring>

namespace s4net {
using host::pad_wire::Bytes;
constexpr int horizon = 7;
static_assert(driver::MOST_CAPTURES > horizon);

struct Counters {
    int rewinds = 0, replayed = 0, largest = 0, stalls = 0, early = 0, speculative = 0;
};

class DriverPeer {
public:
    explicit DriverPeer(int slot) : local(slot) {}
    int confirmed() const { return final; }
    const Counters& counts() const { return stats; }

    // Wire frame n starts at driver frame n-1. A sample may correct a prediction,
    // but cannot release a single frame to the confirmed-output consumer.
    template<class Begin, class Observe, class Confirm>
    bool tick(mu_net::InputTransport& link, Begin begin, Observe observe, Confirm confirm) {
        if ((local != 0 && local != 1) || driver::frame() != uint64_t(head) ||
            link.remote_latest() < final || link.local_latest() < head ||
            link.local_latest() - final > mu_net::kMaxCommitHistory ||
            link.stats().conflicts || link.stats().gaps) return false;

        int first = final + 1;
        for (; first <= head; ++first) {
            Bytes remote;
            if (!prediction(link, first, remote)) return false;
            if (remote != used[first % used.size()]) break;
        }
        const int depth = head + 1 - first;
        if (depth) {
            if (depth > horizon || !driver::restore(first - 1)) return false;
            ++stats.rewinds;
            stats.replayed += depth;
            stats.largest = std::max(stats.largest, depth);
        }
        const int target = std::min({head + 1, link.local_latest(), link.remote_latest() + horizon});
        if (target == head && head < link.local_latest()) ++stats.stalls;
        for (int n = first; n <= target; ++n) {
            Bytes own, remote;
            bool early = false;
            driver::Pads pads{};
            if (!link.local_pad(n, own.data()) || !prediction(link, n, remote, &early) ||
                !host::pad_wire::unpack(own, pads.player[local]) ||
                !host::pad_wire::unpack(remote, pads.player[1 - local])) return false;
            if (early) ++stats.early;
            if (n > link.remote_latest()) ++stats.speculative;
            used[n % used.size()] = remote;
            // restore() retained the first checkpoint, including its undo data.
            if (!depth || n != first) driver::capture();
            begin(n, pads);
            if (driver::step(pads) != driver::Step::Done || driver::frame() != uint64_t(n)) return false;
            observe(n);
        }
        head = target;
        const int through = std::min(head, link.remote_latest());
        while (final < through) confirm(++final);
        link.set_floor(final);
        link.drop_samples_through(link.remote_latest());
        return head - final <= horizon;
    }

private:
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
    std::array<Bytes, horizon + 1> used{};
    Counters stats{};
};
} // namespace s4net
