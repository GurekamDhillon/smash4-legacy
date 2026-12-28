// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -I runtime/ppc tests/netplay/late_hints.cpp net/input_transport.cpp -o late_hints
// Deterministic scheduling from checkpoint_pair.py and peers.py. Only the
// guest and clock are synthetic. No sockets, images or physical input.
#include "../../net/driver_peer.h"
#include <cstdio>
#include <cstdlib>

namespace {
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); std::exit(1); } } while (0)
using namespace s4net;
using Packet = std::vector<uint8_t>;
constexpr int limit = 360;
int head, published;
driver::Pads history[limit+1];
bool saved[limit+1];
Bytes packed(const os::Pad& p) {
    Bytes b;
    CHECK(host::pad_wire::pack(p,b));
    return b;
}
}
namespace driver {
uint64_t frame() { return head; }
void capture() { saved[head] = true; }
bool restore(uint64_t n) {
    CHECK(n >= unsigned(published) && n < frame() && frame()-n <= horizon && saved[n]);
    while (frame() > n) saved[head--] = false;
    return true;
}
Step step(const Pads& pads) {
    CHECK(head < limit);
    history[++head] = pads;
    return Step::Done;
}
}

namespace {
enum class Route { Checkpoint, Holds, Drift };
os::Pad pad(Route route, int t, int slot) {
    os::Pad p{slot ? os::PadKind::Pro : os::PadKind::GameCube};
    if (route == Route::Checkpoint) {
        const int i = (t/(3+slot))%4;
        constexpr uint32_t buttons[]{0,os::PAD_A,0,os::PAD_B};
        constexpr float x[]{.85f,0,-.85f,0};
        p.buttons = buttons[i];
        p.left_x = slot ? -x[i] : x[i];
    } else {
        const int n = t+slot*7;
        p.buttons = n%29 < 2 ? os::PAD_X : n%37 < 3 ? os::PAD_R : 0;
        p.left_x = float((n/13)%3-1)*.8f;
        if (route == Route::Drift) p.left_x += float(n%9-4)/100;
        if (n%53 < 4) p.left_y = -.65f;
        if (n%47 == 0) p.right_x = 1;
        if (!slot && n%31 == 0) p.right_trigger = .44f;
    }
    return p;
}

struct Trial {
    int slot;
    mu_net::InputTransport rx, tx;
    DriverPeer peer;
    Trial(int local, bool early, LateHints mode) : slot(local), peer(slot,0,mode) {
        head = published = 0;
        rx.set_accept_samples(early);
    }
    void deliver(const Packet& p) {
        Packet reply, none;
        CHECK(!p.empty() && rx.on_message(p.data(),p.size(),1,reply));
        if (!reply.empty()) CHECK(tx.on_message(reply.data(),reply.size(),2,none));
    }
    void tick() {
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[](int){},[&](int n){
            CHECK(n == ++published && n <= rx.remote_latest());
            Bytes remote;
            CHECK(rx.remote_pad(n,remote.data()) && remote == packed(history[n].player[1-slot]));
        }));
    }
    void hint(int n, os::Pad p) {
        Packet bytes;
        tx.build_sample(n,packed(p).data(),bytes);
        deliver(bytes);
    }
};
void single_unit(int slot, float x, float y, float dx, float dy, bool immediate) {
    Trial t(slot,true,LateHints::CoalesceLeftStick);
    os::Pad held{os::PadKind::GameCube,0,x,y};
    auto changed = held;
    changed.left_x += dx;
    changed.left_y += dy;
    for (int n : {1,2}) CHECK(t.rx.commit(n,packed(held).data()));
    CHECK(t.tx.commit(1,packed(held).data()));
    Packet packet;
    t.tx.build_commit(1,packet);
    t.deliver(packet);
    t.tick();
    t.tick();
    CHECK(head == 2 && published == 1 && !t.rx.samples().recent_harm());
    t.hint(2,changed);
    t.tick();
    CHECK(t.peer.counts().rewinds == int(immediate) && published == 1);
    CHECK(packed(history[2].player[1-slot]) == packed(immediate ? changed : held));
    CHECK(t.tx.commit(2,packed(held).data()));
    t.tx.build_commit(2,packet);
    t.deliver(packet);
    t.tick();
    CHECK(published == 2 && packed(history[2].player[1-slot]) == packed(held));
}
void edges(int slot) {
    Trial t(slot,true,LateHints::CoalesceLeftStick);
    const int other = 1-slot;
    const os::Pad neutral{os::PadKind::GameCube};
    auto local = [&](int n) { CHECK(t.rx.commit(n,packed(neutral).data())); };
    auto commit = [&](int n, os::Pad pad) {
        CHECK(t.tx.commit(n,packed(pad).data()));
        Packet packet;
        t.tx.build_commit(n,packet);
        t.deliver(packet);
    };
    auto used = [&](int n) { return packed(history[n].player[other]); };
    local(1);
    commit(1,neutral);
    t.tick();
    local(2);
    auto wrong = neutral;
    wrong.left_x = 1;
    t.hint(2,wrong);
    t.tick();
    CHECK(used(2) == packed(wrong) && published == 1);
    commit(2,neutral);
    local(3);
    t.tick();
    CHECK(t.rx.samples().recent_harm() && published == 2 && used(2) == packed(neutral));
    // A late stick change alone can wait. A fresh exact target must still
    // use the newest bytes immediately, even while another hint is held.
    t.hint(3,wrong);
    auto pressed = wrong;
    pressed.buttons = os::PAD_A;
    t.hint(4,pressed);
    local(4);
    t.tick();
    CHECK(used(3) == packed(neutral) && used(4) == packed(pressed) && published == 2);
    // A release forces the entire pending range to replay, including frame 3.
    t.hint(4,wrong);
    t.tick();
    CHECK(used(3) == packed(wrong) && used(4) == packed(wrong) && published == 2);
    t.hint(4,neutral);
    t.tick();
    CHECK(used(4) == packed(neutral)); // newer revision to applied hint
    auto trigger = neutral;
    trigger.right_trigger = .5f;
    t.hint(4,trigger);
    t.tick();
    CHECK(used(4) == packed(trigger));
    t.rx.set_accept_samples(false);
    t.tick();
    CHECK(used(3) == packed(neutral) && used(4) == packed(neutral) && published == 2);
    commit(3,pressed);
    commit(4,trigger);
    t.tick();
    CHECK(published == 4 && used(3) == packed(pressed) && used(4) == packed(trigger));
}
struct Counts { int rewinds{}, replayed{}, predictions{}, matches{}, introduced{}, stalls{}; };
Counts run(Route route, int ms, bool early, LateHints policy) {
    Counts sum;
    const int frames = route == Route::Checkpoint ? 36 : limit;
    const int lag = (ms*60+1000)/1001;
    for (int slot : {0,1}) {
        Trial trial(slot,early,policy);
        Packet commits[limit], samples[limit], outgoing[limit];
        for (int t = 0; t < frames+lag+10 && published < frames; ++t) {
            if (t < frames) {
                CHECK(trial.rx.commit(t+1,packed(pad(route,t,slot)).data()));
                trial.rx.build_commit(t+1,outgoing[t]);
                CHECK(trial.tx.commit(t+1,packed(pad(route,t,1-slot)).data()));
                if (early && t+1 < frames) {
                    auto p = pad(route,t+1,1-slot);
                    if (route == Route::Checkpoint && (t+1)%11 == 0) p.left_x = p.left_x > 0 ? -.93f : .93f;
                    if (route != Route::Checkpoint && (t+1)%19 == 0) p.left_x = pad(route,t,1-slot).left_x;
                    trial.tx.build_sample(t+2,packed(p).data(),samples[t]);
                    CHECK(!samples[t].empty());
                }
                trial.tx.build_commit(t+1,commits[t]);
            }
            const int due = t-lag;
            if (due >= 0 && due < frames) {
                Packet reply;
                CHECK(trial.tx.on_message(outgoing[due].data(),outgoing[due].size(),t+1,reply));
                trial.tx.set_floor(due+1);
                trial.deliver(commits[due]);
                if (!samples[due].empty()) trial.deliver(samples[due]);
            }
            trial.tick();
        }
        CHECK(published == frames);
        for (int n = 1; n <= frames; ++n) for (int i : {0,1})
            CHECK(packed(history[n].player[i]) == packed(pad(route,n-1,i)));
        const auto& c = trial.peer.counts();
        sum.rewinds += c.rewinds;
        sum.replayed += c.replayed;
        sum.predictions += c.first_predictions;
        sum.matches += c.prediction_matches;
        sum.introduced += c.introduced;
        sum.stalls += c.stalls;
    }
    return sum;
}
}
int main() {
    for (int slot : {0,1}) {
        edges(slot);
        single_unit(slot,.11f,0,.01f,0,false);
        single_unit(slot,.12f,0,.01f,0,true);
        single_unit(slot,-.13f,0,.01f,0,true);
        single_unit(slot,0,.30f,0,-.01f,true);
        single_unit(slot,0,.66f,0,.01f,true);
        single_unit(slot,0,-.66f,0,-.01f,true);
        single_unit(slot,.69f,.20f,.01f,0,true);
    }
    for (auto route : {Route::Checkpoint,Route::Holds,Route::Drift}) for (int ms : {0,40,80,120}) {
        const auto off = run(route,ms,false,LateHints::Immediate);
        const auto on = run(route,ms,true,LateHints::Immediate);
        const auto candidate = run(route,ms,true,LateHints::CoalesceLeftStick);
        std::printf("route=%d ms=%d off=%d/%d on=%d/%d candidate=%d/%d matches=%d/%d introduced=%d/%d stalls=%d/%d\n",
            int(route),ms,off.rewinds,off.replayed,on.rewinds,on.replayed,candidate.rewinds,candidate.replayed,
            on.matches,candidate.matches,on.introduced,candidate.introduced,on.stalls,candidate.stalls);
        CHECK(candidate.stalls == on.stalls && candidate.predictions == on.predictions);
        CHECK(candidate.matches == on.matches && candidate.introduced == on.introduced);
        CHECK(candidate.replayed <= on.replayed && candidate.rewinds <= on.rewinds);
        if (route == Route::Checkpoint && ms == 80) {
            CHECK(off.rewinds == 21 && off.replayed == 102);
            CHECK(on.rewinds == 30 && on.replayed == 122);
            CHECK(candidate.replayed < off.replayed);
        }
    }
    std::puts("PASS exact samples, releases, corrections and 36 deterministic comparisons");
}
