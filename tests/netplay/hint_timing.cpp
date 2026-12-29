// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -I runtime/ppc tests/netplay/hint_timing.cpp net/input_transport.cpp -o hint_timing
// Measure where replays start. Mirrors the peers.py input pattern and
// session_trial.cpp report times. Synthetic guest and fixed packet queues,
// no sockets, real-time scheduling, title performance or game-end signals.
#include "../../net/driver_peer.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
namespace {
using namespace s4net;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); std::exit(1); } } while (0)
constexpr int frames = 120;
int head, published, captures;
driver::Pads history[frames+1];
bool saved[frames+1];
Bytes packed(const os::Pad& pad) {
    Bytes out;
    CHECK(host::pad_wire::pack(pad,out));
    return out;
}
bool drift;
os::Pad pad(int t, int slot) {
    if (drift) { // Same controller route as late_hints.cpp, with the session report cadence.
        os::Pad p{slot ? os::PadKind::Pro : os::PadKind::GameCube};
        int n = t+slot*7;
        p.buttons = n%29 < 2 ? os::PAD_X : n%37 < 3 ? os::PAD_R : 0;
        p.left_x = float((n/13)%3-1)*.8f + float(n%9-4)/100;
        if (n%53 < 4) p.left_y = -.65f;
        if (n%47 == 0) p.right_x = 1;
        if (!slot && n%31 == 0) p.right_trigger = .44f;
        return p;
    }
    int i = t/(3+slot), f = i*(3+slot);
    auto axis = [&](int k) { return ((f*k+79*slot)%201-100)/100.f; };
    constexpr uint32_t buttons[]{0,os::PAD_A|os::PAD_STICK_L,os::PAD_B|os::PAD_STICK_R,
                                 os::PAD_ZL|os::PAD_ZR,os::PAD_DOWN|os::PAD_LEFT};
    return {slot ? os::PadKind::Pro : os::PadKind::GameCube, buttons[i%5],
            axis(17),axis(29),axis(31),axis(13),slot ? 0.f : f%101/100.f,
            slot ? 0.f : (f*19)%101/100.f};
}
}
namespace driver {
uint64_t frame() { return head; }
void capture() { saved[head] = true; ++captures; }
bool restore(uint64_t n) {
    CHECK(n >= unsigned(published) && n < frame() && frame()-n <= horizon && saved[n]);
    while (frame() > n) saved[head--] = false;
    return true;
}
Step step(const Pads& p) {
    CHECK(head < frames);
    history[++head] = p;
    return Step::Done;
}
}
namespace {
using Packet = std::vector<uint8_t>;
struct Arrival { int due, hint; Packet to_rx,to_tx; };
struct Totals {
    int hints{}, expired{}, same_tick{}, after_use{}, age4{};
    int rewinds{}, replay{}, spec{}, spec_steps{}, drain{}, drain_steps{};
    int rescued{}, introduced{}, stalls{};
    int captures{}, baseline{};
};
struct Trace {
    Bytes first[frames+1];
    int confirmed_at[frames+1];
};
void run(int slot, int delay_us, Totals& stats, LateHints policy, Trace& trace) {
    head = published = captures = 0;
    std::fill_n(saved,frames+1,false);
    DriverPeer peer(slot,0,policy);
    mu_net::InputTransport rx,tx;
    rx.set_accept_samples(true);
    host::subframe::Stream stream;
    std::deque<Arrival> arrivals;
    uint64_t serial = 0;
    for (int tick=0; published<frames && tick<2*frames; ++tick) {
        int now = 20000 + tick*1001000/60;
        int n = rx.local_latest()+1;
        // Symmetric commit timing. Stop sampling when the queue is full.
        if (n <= frames && n-1-published < horizon+1) {
            if (n>1) for (int lead : {10000,4000}) {
                auto p = pad(n-1,1-slot);
                if (lead == 10000) {
                    if ((n-1)%53 == 0) p.left_x = p.left_x>0 ? -.9f : .9f;
                    if ((n-1)%12 == 4) p.buttons ^= os::PAD_ZR;
                }
                auto result = stream.observe({1,n,++serial,uint64_t(now-lead)},packed(p),
                    [&](int target,const Bytes& bytes) {
                        CHECK(target == n);
                        Arrival msg{now-lead+delay_us,n,{},{}};
                        tx.build_sample(n,bytes.data(),msg.to_rx);
                        CHECK(!msg.to_rx.empty());
                        arrivals.push_back(std::move(msg));
                        return true;
                    });
                CHECK(result == host::subframe::Result::Sent || result == host::subframe::Result::Quiet);
            }
            Bytes remote = packed(pad(n-1,1-slot));
            CHECK(rx.commit(n,packed(pad(n-1,slot)).data()));
            CHECK(tx.commit(n,remote.data()) && stream.committed(1,n,remote));
            Arrival msg{now+delay_us,0,{},{}};
            tx.build_commit(now,msg.to_rx);
            rx.build_commit(now,msg.to_tx);
            arrivals.push_back(std::move(msg));
        }
        std::vector<int> received;
        while (!arrivals.empty() && arrivals.front().due <= now) {
            const auto& a = arrivals.front();
            Packet reply;
            CHECK(rx.on_message(a.to_rx.data(),a.to_rx.size(),now,reply));
            if (a.hint) {
                ++stats.hints;
                stats.expired += a.hint <= rx.remote_latest();
                stats.after_use += a.hint <= head;
                stats.age4 += head-a.hint+1 >= 4;
                received.push_back(a.hint);
            } else CHECK(tx.on_message(a.to_tx.data(),a.to_tx.size(),now,reply));
            arrivals.pop_front();
        }
        int committed = rx.remote_latest();
        for (int f : received) stats.same_tick += f <= committed;
        int prev = head, confirmed_before = published;
        auto before = peer.counts();
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[](int){},[&](int f) {
            CHECK(f == ++published && f <= committed);
            if (policy == LateHints::Immediate) trace.confirmed_at[f] = tick;
            else CHECK(trace.confirmed_at[f] == tick);
            for (int side : {0,1}) CHECK(packed(history[f].player[side]) == packed(pad(f-1,side)));
        }));
        if (head > prev) {
            auto initial = packed(history[head].player[1-slot]);
            if (policy == LateHints::Immediate) trace.first[head] = initial;
            else CHECK(trace.first[head] == initial);
        }
        tx.set_floor(published);
        int depth = peer.counts().replayed - before.replayed;
        CHECK(peer.counts().rewinds - before.rewinds == int(depth>0));
        const int old_cost = head-prev + std::max(0,depth-1);
        const int locked = std::min(prev,committed) - (prev-depth+1);
        CHECK(peer.counts().captures == captures);
        // Only the zero-delay route delivers all commits before first use.
        // All other schedules retain the ordinary speculative save count.
        const bool paired = delay_us == 0 && head > prev && head % 2 == 0;
        if (paired) CHECK(confirmed_before == prev && published == head);
        CHECK(captures-before.captures == old_cost-std::max(0,locked)-int(paired));
        // Any unconfirmed input may still change, including on a drain.
        for (int f=published; f<head; ++f) CHECK(saved[f]);
        stats.baseline += old_cost;
        // An authoritative mismatch must precede any purely speculative one.
        if (depth && prev-depth+1 > committed) {
            ++stats.spec;
            stats.spec_steps += depth;
            if (prev == frames) {
                ++stats.drain;
                stats.drain_steps += depth;
            }
        }
    }
    CHECK(published == frames && head == frames);
    const auto& c = peer.counts();
    stats.rewinds += c.rewinds;
    stats.replay += c.replayed;
    stats.rescued += c.rescued;
    stats.introduced += c.introduced;
    stats.stalls += c.stalls;
    stats.captures += captures;
}

// Establish a previously harmful hint first. The strict policy must still
// respect every guard, and must not defer authoritative corrections.
void guard(int slot, os::Pad held, os::Pad changed, bool defer, int span = 4) {
    head = published = 0;
    std::fill_n(saved,frames+1,false);
    DriverPeer peer(slot,0,LateHints::CoalesceOldDrift);
    mu_net::InputTransport rx,tx;
    rx.set_accept_samples(true);
    auto send = [&](int n, os::Pad p, bool hint) {
        Packet packet,reply;
        if (hint) tx.build_sample(n,packed(p).data(),packet);
        else {
            CHECK(tx.commit(n,packed(p).data()));
            tx.build_commit(n,packet);
        }
        CHECK(!packet.empty() && rx.on_message(packet.data(),packet.size(),n,reply));
    };
    auto tick = [&](bool commit) {
        if (commit) CHECK(rx.commit(head+1,packed(held).data()));
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[](int){},[&](int f) {
            CHECK(f == ++published && f <= rx.remote_latest());
            Bytes actual;
            CHECK(rx.remote_pad(f,actual.data()) && packed(history[f].player[1-slot]) == actual);
        }));
    };
    auto remote = [&](int f) { return packed(history[f].player[1-slot]); };
    send(1,held,false);
    tick(true);
    auto harmful = held;
    harmful.buttons ^= os::PAD_B;
    send(2,harmful,true);
    tick(true);
    send(2,held,false);
    for (int i=0; i<span; ++i) tick(true);
    CHECK(rx.samples().recent_harm() && published==2 && head==2+span);
    int before = peer.counts().rewinds;
    send(3,changed,true);
    tick(true);
    CHECK(peer.counts().rewinds == before + !defer);
    CHECK(remote(3) == packed(defer ? held : changed));
    CHECK(remote(head) == packed(changed) && published==2);
    if (defer) {
        // Withdrawing the hint must correct its already-applied tail now.
        rx.set_accept_samples(false);
        tick(false);
        CHECK(remote(head)==packed(held) && peer.counts().rewinds==before+1);
    }
    send(3,changed,false);
    tick(false);
    CHECK(published==3 && remote(3)==packed(changed));
}
void guards(int slot) {
    os::Pad a{os::PadKind::GameCube,0,.45f,.5f};
    auto b=a;
    b.left_x=.47f;
    guard(slot,a,b,true);
    guard(slot,a,b,false,3);
    b.left_x=.48f;
    guard(slot,a,b,false);
    b.left_x=.46f;
    b.buttons=os::PAD_A;
    guard(slot,a,b,false);
    b.buttons=0;
    b.right_trigger=.01f;
    guard(slot,a,b,false);
    b.right_trigger=0;
    b.right_x=.01f;
    guard(slot,a,b,false);
    a.left_x=.01f;
    b=a;
    b.left_x=-.01f;
    guard(slot,a,b,false);
    a.left_y=.66f;
    b=a;
    b.left_y=.67f;
    guard(slot,a,b,false);
}
}
int main() {
    for (int slot : {0,1}) guards(slot);
    for (bool route : {false,true}) for (int ms : {0,40,80,120}) {
        drift = route;
        Totals totals[3]{};
        constexpr LateHints policies[]{LateHints::Immediate, LateHints::CoalesceLeftStick,
                                       LateHints::CoalesceOldDrift};
        // Sweep a fixed extra queue delay across nearly one frame.
        for (int extra=0;extra<16000;extra+=1000)
            for (int slot : {0,1}) {
                Trace trace{};
                for (int i=0; i<3; ++i) run(slot,ms*1000+extra,totals[i],policies[i],trace);
            }
        auto& t = totals[0];
        for (const auto& b : totals) {
            CHECK(b.captures<=b.baseline);
            std::printf("captures=%d/%d ",b.captures,b.baseline);
        }
        CHECK(t.hints > 0 && !t.expired && t.same_tick && (!ms || t.spec) && t.drain <= t.spec);
        for (int i : {1,2}) {
            const auto& b = totals[i];
            CHECK(b.hints==t.hints && b.stalls==t.stalls && b.rescued==t.rescued && b.introduced==t.introduced);
            std::printf("policy=%d rewind=%d/%d ",i,b.rewinds,b.replay);
        }
        if (drift && ms >= 80) {
            CHECK(totals[2].rewinds < t.rewinds && totals[2].replay < t.replay);
        } else CHECK(totals[2].rewinds == t.rewinds && totals[2].replay == t.replay);
        std::printf("route=%d ms=%d hints=%d expired=%d same_tick=%d after_use=%d age4=%d rewind=%d/%d "
                    "spec=%d/%d drain=%d/%d rescued=%d introduced=%d stalls=%d\n",
                    int(drift),ms,t.hints,t.expired,t.same_tick,t.after_use,t.age4,t.rewinds,t.replay,
                    t.spec,t.spec_steps,t.drain,t.drain_steps,t.rescued,t.introduced,t.stalls);
    }
}
