// SPDX-License-Identifier: GPL-3.0-or-later
// Both claim orders, delayed options and ownership changes across a correction.
// The fixture supplies one connected cliff, one animation tick per input tick.
#include "../../game/ledge_pair.h"
#include "../../net/driver_peer.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay::ledge;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"ledge line %d\n",__LINE__); std::exit(1); } } while(0)
constexpr int last = s4net::horizon + 1;
struct Result {
    Choice option{Action::Wait};
    int first = 0, second = 0;
    unsigned lock = 0;
    bool operator==(const Result&) const = default;
};
struct Model {
    int slot, side;
    float percent;
    int frame = 0;
    Pair pair{};
    os::Pad previous{};
    Result result{};

    void step(const driver::Pads& pads) {
        ++frame;
        const auto& p = pads.player[slot];
        Contact edge{};
        (side > 0 ? edge.left : edge.right).reachable = true;
        pair.advance_lock(slot);
        if (frame == 1) CHECK(pair.try_catch(slot,edge,true,true,0,percent)==side);
        if (pair.holder(slot)) {
            const auto press = p.buttons & ~previous.buttons;
            const auto stick = [](float x,float y) { return Stick{x,y,std::atan2(y,std::abs(x))}; };
            Input i{percent,side,bool(press&os::PAD_A),bool(press&os::PAD_L),bool(press&os::PAD_X),
                    true,stick(p.left_x,p.left_y),stick(p.right_x,p.right_y),previous.right_x,previous.right_y};
            auto picked = pair.input(slot,i);
            CHECK(picked);
            result.option = *picked;
            pair.animate(slot);
        }
        pair.try_catch(1-slot,edge,true,true,0,0);
        result.first = pair.holder(slot);
        result.second = pair.holder(1-slot);
        result.lock = pair.cooldown(slot);
        previous=p;
    }
};
Model sim{};
std::array<Model,last> saves;
}
namespace driver {
uint64_t frame() { return sim.frame; }
void capture() { saves.at(sim.frame)=sim; }
bool restore(uint64_t n) {
    sim=saves.at(n);
    return frame()==n;
}
Step step(const Pads& pads) { sim.step(pads); return Step::Done; }
}
namespace {
void trial(int slot,int side,float percent,Action option,bool secondary) {
    sim={slot,side,percent};
    auto clean=sim;
    std::array<Result,last+1> want{}, actual{};
    mu_net::InputTransport tx,rx;
    s4net::DriverPeer peer(1-slot);
    std::vector<uint8_t> packet,reply;
    int shown=0;
    auto tick=[&] {
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[&](int n){actual[n]=sim.result;},
                        [&](int n){CHECK(n==++shown && actual[n]==want[n]);}));
    };
    auto deliver=[&] {
        tx.build_commit(200,packet);
        CHECK(rx.on_message(packet.data(),packet.size(),100,reply));
    };
    for (int n=1;n<=last;++n) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        auto& p=pads.player[slot];
        if (n==2) {
            switch (option) {
            case Action::Drop: p.left_y=-1; break;
            case Action::Climb: p.left_x=float(side); break;
            case Action::Jump: p.buttons=os::PAD_X; break;
            case Action::Attack: if (secondary) p.right_y=1; else p.buttons=os::PAD_A; break;
            case Action::Roll: if (secondary) p.right_x=float(side); else p.buttons=os::PAD_L; break;
            default: CHECK(false);
            }
        }
        for (int i : {0,1}) {
            host::pad_wire::Bytes bytes;
            CHECK(host::pad_wire::pack(pads.player[i],bytes));
            CHECK(host::pad_wire::unpack(bytes,pads.player[i]));
            CHECK((i==slot ? tx : rx).commit(n,bytes.data()));
        }
        clean.step(pads);
        want[n]=clean.result;
        if (n==1) deliver();
        tick();
        CHECK(shown==1 && sim.result.first==side && !sim.result.second);
    }
    CHECK(want[1].first==side && !want[1].second);
    CHECK(!want[2].first && want[2].second==side);
    const auto speed=percent<100 ? Variant::Quick : Variant::Slow;
    CHECK(want[2].option==Choice{option,option==Action::Drop ? Variant::None : speed});
    CHECK(want[2].lock==(option==Action::Drop ? 30u : 0u));
    deliver(); tick();
    CHECK(shown==last && actual==want && peer.counts().replayed==7);
    deliver(); tick();
    CHECK(shown==last && peer.counts().rewinds==1);
}
}
int main() {
    int count=0;
    for (int slot : {0,1}) for (int side : {-1,1}) for (float pct : {99.f,100.f}) {
        for (auto action : {Action::Drop,Action::Climb,Action::Attack,Action::Roll,Action::Jump}) {
            trial(slot,side,pct,action,false);
            ++count;
            if (action==Action::Attack || action==Action::Roll) {
                trial(slot,side,pct,action,true);
                ++count;
            }
        }
        Pair pair;
        Contact edge{};
        (side>0?edge.left:edge.right).reachable=true;
        CHECK(pair.try_catch(slot,edge,true,true,0,pct)==side);
        CHECK(!pair.try_catch(1-slot,edge,true,true,0,pct));
        CHECK(pair.try_catch(1-slot,edge,false,false,0,pct)==side);
        pair.reset(1-slot);
        Input neutral{pct,side,false,false,false,true};
        for (int n=0;n<(pct<100 ? 640 : 480);++n) {
            CHECK(pair.input(slot,neutral)==Choice{Action::Wait});
            pair.animate(slot);
        }
        CHECK(pair.input(slot,neutral)==Choice{Action::Timeout});
        CHECK(!pair.input(slot,neutral));
        for (int n=0;n<30;++n) {
            CHECK(!pair.try_catch(slot,edge,true,true,0,pct));
            pair.advance_lock(slot);
        }
        CHECK(pair.try_catch(slot,edge,true,true,0,pct)==side);
    }
    std::printf("PASS %d seven-frame ledge corrections and %d confirmations on synthetic contacts\n",count,count*last);
}
