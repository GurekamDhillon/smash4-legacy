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

// One receiver clock. A recovered pad arrives with its containing COMMIT,
// not a simulation interval before the newest pad in the packet.
void late_read(uint64_t origin, int base) {
    InputTransport tx, rx;
    constexpr int tick = 16683;
    tx.reset(tick,base);
    rx.reset(tick,base);
    host::pad_wire::Bytes pad{};
    auto next = [&](int frame) {
        Packet p;
        CHECK(tx.commit(frame,pad.data()));
        tx.build_commit(origin + tick*frame,p);
        return p;
    };
    auto check = [&](int frame, uint64_t elapsed, int64_t expected) {
        int64_t lead = -123456789;
        CHECK(rx.remote_early_us(frame,origin+elapsed,&lead) && lead == expected);
    };
    int64_t ignored = 0;
    CHECK(!rx.remote_early_us(1,origin,&ignored));
    const auto first = next(1);
    const auto lost = next(2);
    const auto burst = next(3);
    receive(rx,first,origin+20000);
    receive(rx,burst,origin+100000);
    check(2,100100,100);
    check(3,100100,100);
    check(1,100100,80100);
    check(4,100100,100-tick);
    receive(rx,lost,origin+102000);
    receive(rx,burst,origin+103000);
    check(2,103100,3100);
    CHECK(!rx.remote_early_us(2,origin+99000,&ignored));
    // Force ring reuse. Old receipts cannot inherit the new one's time.
    constexpr int newest = 3 + kRollbackHorizon + kMaxInputDelay + 1;
    for (int n = 4; n <= newest; ++n)
        receive(rx,next(n),origin+100000+n*tick);
    const uint64_t now = origin+100000+newest*tick;
    CHECK(!rx.remote_early_us(3,now,&ignored));
    CHECK(rx.remote_early_us(4,now,&ignored) && ignored == (newest-4)*tick);
    CHECK(rx.remote_early_us(newest,now,&ignored) && ignored == 0);
    rx.reset(tick,base+kGameFrameSpan);
    receive(rx,burst,now);
    CHECK(!rx.remote_early_us(2,now,&ignored));
    tx.reset(tick,base+kGameFrameSpan);
    CHECK(tx.commit(1,pad.data()));
    Packet zero;
    tx.build_commit(0,zero);
    receive(rx,zero,0);
    CHECK(rx.remote_early_us(1,100,&ignored) && ignored == 100);
    CHECK(!rx.remote_early_us(1,UINT64_MAX,&ignored));
    CHECK(!rx.remote_early_us(0,100,&ignored));
    CHECK(!rx.remote_early_us(kGameFrameSpan,100,&ignored));
    CHECK(!rx.remote_early_us(1,100,nullptr));
    // Seeing a packet that doesn't cover the gap is not a pad receipt.
    for (int n = 2; n <= kMaxCommitHistory+2; ++n) CHECK(tx.commit(n,pad.data()));
    Packet gap;
    tx.build_commit(3000000,gap);
    CHECK(receive(rx,gap,3001000).empty() && rx.stats().gaps == 1);
    CHECK(rx.remote_early_us(1,3001100,&ignored) && ignored == 3001100);
    CHECK(rx.remote_early_us(2,3001100,&ignored) && ignored == 3001100-tick);
}
}

int main() {
    rematch(0);
    rematch(mu_net::kGameFrameSpan);
    order_and_wrap();
    authoritative_timing();
    late_read(0,0);
    late_read((uint64_t(1)<<32)-50000,kGameFrameSpan);
    std::puts("PASS late-read time through jitter, recovered bursts, clock wrap and rematch reset");
    std::puts("PASS reconnect, rematch, duplicate, reordered and expired replies, clock wrap and ACK priority");
}
