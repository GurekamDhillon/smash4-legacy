// SPDX-License-Identifier: GPL-3.0-or-later
// peer_burst IMAGE — synthetic driver fixture only. No sockets or device output.
#include "../../net/driver_peer.h"
#include "../../net/input_transport.cpp"
#include "../../host/confirmed_audio.h"
#include "../../runtime/state/save.h"
#include "game.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); std::exit(1); } } while (0)
constexpr int end = 8;
static_assert(s4net::horizon == end-1);
struct Output { driver::Hashes hashes; uint32_t pictures; };
using Trace = std::array<Output,end+1>;

// Pin the tiny generated fixture as well as its image before touching
// scratch memory. A regenerated fixture needs an explicit review.
bool fixture(const char* path) {
    if (game::entry != 0x02000000 || game::function_count != 2 || game::import_count != 24 ||
        game::data_end != 0x100063dc) return false;
    std::ifstream file(path,std::ios::binary);
    std::array<char,1350> bytes{};
    if (!file.read(bytes.data(),bytes.size()) || file.peek()!=EOF) return false;
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char byte : bytes) h = (h ^ byte) * 0x100000001b3ull;
    return h == 0x322005979a7df863ull;
}
driver::Pads inputs(int n) {
    return {{{os::PadKind::GameCube,0,n%2 ? .5f : -.5f},
             {os::PadKind::Pro,0,n%2 ? -.25f : .25f}}};
}
void scratch(int n, const driver::Pads& pads) {
    // Accumulate on one page across skipped captures. On another page
    // exercise first use, a repeated write, and a transition back to zero.
    constexpr uint32_t a=0x10040000, b=0x10042000;
    unsigned bits = unsigned(pads.player[0].left_x > 0) + 2u*unsigned(pads.player[1].left_x < 0);
    os::wr32(a,os::rd32(a)*5u + bits + 1);
    if (n==3 || n==4) os::wr32(b,bits+1);
    if (n==6) os::wr32(b,0);
}
Trace linear(const char* image) {
    CHECK(driver::start(image,{}));
    Trace trace{};
    for (int n=1;n<=end;++n) {
        const auto pads=inputs(n);
        scratch(n,pads);
        CHECK(driver::step(pads)==driver::Step::Done);
        trace[n]={driver::hashes(),driver::pictures()};
    }
    return trace;
}
void run(const char* image, const Trace& expected, int seat, int split) {
    CHECK(driver::start(image,{}));
    host::ConfirmedAudio audio;
    CHECK(audio.install());
    s4net::DriverPeer peer(seat);
    mu_net::InputTransport tx,rx;
    tx.reset(16683);
    rx.reset(16683);
    auto commit = [](mu_net::InputTransport& link,int n,int slot) {
        host::pad_wire::Bytes bytes{};
        CHECK(host::pad_wire::pack(inputs(n).player[slot],bytes) && link.commit(n,bytes.data()));
    };
    auto batch = [&](int last) {
        for (int n=tx.local_latest()+1;n<=last;++n) commit(tx,n,1-seat);
        std::vector<uint8_t> packet,reply;
        tx.build_commit(last,packet);
        CHECK(rx.on_message(packet.data(),packet.size(),last+1,reply) && rx.remote_latest()==last);
    };
    int published=0, blocks=0;
    Trace pending{};
    auto begin = [&](int n,const driver::Pads& pads) {
        CHECK(audio.begin(n));
        scratch(n,pads);
    };
    auto record = [&](int n) {
        CHECK(audio.finish());
        pending[n]={driver::hashes(),driver::pictures()};
    };
    auto confirm = [&](int n) {
        CHECK(n==++published && pending[n].hashes==expected[n].hashes &&
              pending[n].pictures==expected[n].pictures);
        uint64_t heard=0;
        auto consume = [&](sound::Device device,const int16_t* samples) {
            ++blocks;
            for (int i=0;i<2*sound::PAIRS;++i) {
                heard=(heard ^ uint16_t(samples[i]) ^ uint64_t(device)<<16)*0x100000001b3ull;
                heard^=heard>>31;
            }
        };
        CHECK(audio.publish(n,consume) && heard==expected[n].hashes.heard);
    };
    // In-order commits with an optional one-tick gap after a skipped
    // save. Both the shadow pages and the saved thread state must be
    // current on the very first speculative tick after this prefix.
    const auto& counts=peer.counts();
    if (split == 0 || split == -1) {
        const bool gap = split == -1;
        for (int n=1;n<=end;++n) {
            commit(rx,n,seat);
            if (!gap || n != 5) batch(n);
            CHECK(peer.tick(rx,begin,record,confirm));
            CHECK(published == (gap && n == 5 ? 4 : n));
            CHECK(counts.captures == (n+1)/2 + int(gap && n>=6));
        }
        CHECK(blocks>0 && driver::frame()==end && counts.rewinds==int(gap) &&
              counts.replayed==int(gap) && counts.first_predictions==int(gap));
        return;
    }
    for (int n=1;n<end;++n) {
        commit(rx,n,seat);
        CHECK(peer.tick(rx,begin,record,confirm));
    }
    CHECK(!published && counts.captures==7 && driver::frame()==7);
    batch(split);
    commit(rx,end,seat);
    CHECK(peer.tick(rx,begin,record,confirm));
    CHECK(published==split && counts.replayed==7 && counts.captures==7+end-split);
    // Both sticks alternate, so the first remaining prediction disagrees
    // with the next commit. Drain with no new local tick.
    batch(end);
    CHECK(peer.tick(rx,begin,record,confirm));
    CHECK(published==end && driver::frame()==end && blocks>0 && counts.rewinds==2 &&
          counts.replayed==7+end-split && counts.captures==7+end-split);
}
}
int main(int argc,char** argv) {
    if (argc!=2 || !fixture(argv[1])) {
        std::fputs("Requires the pinned synthetic driver fixture and image.\n",stderr);
        return 2;
    }
    const auto expected=linear(argv[1]);
    for (int seat : {0,1}) for (int split=-1;split<end;++split) run(argv[1],expected,seat,split);
    CHECK(!state::stats.digest_fallback);
    std::puts("PASS 14 synthetic bursts, 4 steady/gapped runs, 144 confirmed outputs");
}
