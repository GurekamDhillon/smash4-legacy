// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 tests/netplay/rematch_timing.cpp net/input_transport.cpp -o timing
// A deterministic clock and two real transports. No sockets or game assets.
#include "../../net/input_transport.h"
#include <cstdio>
#include <cstdlib>

namespace {
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); std::exit(1); } } while (0)
using namespace mu_net;
using Packet = std::vector<uint8_t>;
Packet receive(InputTransport& peer, const Packet& bytes, uint64_t now) {
    Packet reply;
    CHECK(peer.on_message(bytes.data(),bytes.size(),now,reply));
    return reply;
}
Packet probe(InputTransport& local, InputTransport& remote, uint64_t now) {
    Packet ping;
    local.build_ping(now,ping);
    CHECK(ping.size() == 5 && ping[0] == kMsgPing);
    auto pong = receive(remote,ping,now+1);
    CHECK(pong.size() == 5 && pong[0] == kMsgPong);
    return pong;
}
void rematch(int base) {
    InputTransport local, remote;
    const auto old = probe(local,remote,10000);
    local.reset(16683,base);
    remote.reset(16683,base);
    CHECK(receive(local,old,30000).empty());
    CHECK(!local.has_ping());
    const auto current = probe(local,remote,40000);
    CHECK(receive(local,old,50000).empty() && !local.has_ping());
    CHECK(receive(local,current,70000).empty());
    CHECK(local.has_ping() && local.ping_us() == 30000);
    CHECK(receive(local,current,90000).empty() && local.ping_us() == 30000);
    CHECK(receive(local,old,100000).empty() && local.ping_us() == 30000);
    CHECK(!local.remote_latest() && !local.peer_ack() && !local.time_samples());
    CHECK(!local.stats().malformed);
}
void order_and_wrap() {
    InputTransport a,b;
    const uint64_t wrap = uint64_t(1)<<32;
    const auto slow = probe(a,b,wrap-300000);
    const auto fast = probe(a,b,wrap-50000);
    CHECK(receive(a,fast,wrap+10000).empty() && a.ping_us() == 60000);
    CHECK(receive(a,slow,wrap+20000).empty() && a.ping_us() == 60000);
    a.reset(16683);
    const auto delayed = probe(a,b,0);
    for (unsigned i=1;i<=8;++i) probe(a,b,i*250000);
    CHECK(receive(a,delayed,2000000).empty() && a.has_ping() && a.ping_us() == 2000000);
    a.reset(16683);
    const auto expired = probe(a,b,42);
    CHECK(receive(a,expired,2000043).empty() && !a.has_ping());
    CHECK(receive(a,expired,wrap+43).empty() && !a.has_ping());
}
void authoritative_timing() {
    InputTransport a,b;
    const auto pregame = probe(a,b,100);
    host::pad_wire::Bytes pad{};
    Packet commit;
    CHECK(a.commit(1,pad.data()));
    a.build_commit(100000,commit);
    const auto first = receive(b,commit,120000);
    CHECK(a.commit(2,pad.data()));
    a.build_commit(130000,commit);
    const auto next = receive(b,commit,150000);
    CHECK(receive(a,next,160000).empty() && a.peer_ack() == 2 && a.ping_us() == 30000);
    CHECK(receive(a,first,170000).empty() && a.peer_ack() == 2 && a.ping_us() == 30000);
    CHECK(receive(a,pregame,180000).empty() && a.ping_us() == 30000);
    CHECK(a.stats().acks_received == 2);
    // A later timing observation does not cancel progress carried by an
    // older datagram. The ACK still retires its newly acknowledged frame.
    CHECK(a.commit(3,pad.data()));
    a.build_commit(190000,commit);
    const auto older = receive(b,commit,210000);
    const auto newer = probe(a,b,200000);
    CHECK(receive(a,newer,230000).empty() && a.ping_us() == 30000);
    CHECK(receive(a,older,260000).empty() && a.peer_ack() == 3 && a.ping_us() == 30000);
}
}

int main() {
    rematch(0);
    rematch(mu_net::kGameFrameSpan);
    order_and_wrap();
    authoritative_timing();
    std::puts("PASS reconnect, rematch, duplicate, reordered and expired replies, clock wrap and ACK priority");
}
