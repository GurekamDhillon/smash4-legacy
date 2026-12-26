// SPDX-License-Identifier: GPL-3.0-or-later
// No socket or guest required. Exercise the actual COMMIT codec in both directions.
#include "../../net/input_transport.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace mu_net;
using Packet = std::vector<uint8_t>;
void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(1);
    }
}
void reordered(uint64_t stamp, uint64_t delta, int base) {
    InputTransport sender, receiver;
    sender.reset(16667, base);
    receiver.reset(16667, base);
    uint8_t pad[kPadWireSize]{};
    require(sender.commit(1, pad), "first pad");
    Packet initial, final, reply;
    sender.build_commit(stamp, initial);
    // The sender caught up without sampling another pad.
    sender.set_checksum(1, 123);
    sender.build_commit(stamp + delta, final);
    auto deliver = [&](const Packet& packet, uint64_t now) {
        require(receiver.on_message(packet.data(), packet.size(), now, reply), "commit refused");
    };
    deliver(final, 100);
    deliver(initial, 101);
    require(receiver.remote_checksum_frame() == 1 && receiver.remote_checksum() == 123,
            "late heartbeat erased final agreement");
    require(receiver.remote_latest() == 1 && receiver.last_progress_us() == 100,
            "duplicate advanced simulation");
    require(receiver.stats().acks_sent == 1 && !receiver.stats().conflicts, "duplicate side effects");

    // A genuinely newer pair still replaces the old one verbatim, even with a zero.
    sender.set_checksum(1, 0);
    sender.build_commit(stamp + delta + 1, initial);
    deliver(initial, 102);
    deliver(final, 103);
    require(receiver.remote_checksum_frame() == 1 && !receiver.remote_checksum(), "stale check restored");

    receiver.reset(16667, base + kGameFrameSpan);
    deliver(final, 104);
    require(receiver.stats().other_game == 1 && !receiver.remote_latest(), "old rematch frame leaked");
    sender.reset(16667, base + kGameFrameSpan);
    require(sender.commit(1, pad), "rematch pad");
    sender.set_checksum(1, 456);
    sender.build_commit(1, final);
    deliver(final, 105);
    require(receiver.remote_checksum() == 456, "rematch inherited heartbeat order");
}
}

int main() {
    reordered(200, 30, 0);
    reordered(0xfffffff0ULL, 32, mu_net::kGameFrameSpan);
    reordered(200, 0, 0);
    std::puts("PASS final heartbeat reordering, timestamp wrap, equal stamps and rematch isolation");
}
