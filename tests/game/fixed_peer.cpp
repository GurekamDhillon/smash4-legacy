// SPDX-License-Identifier: GPL-3.0-or-later
// Only contact, scene integration and the guest clock are scripted.
// Prediction, packet decoding, correction and reactions use the production host.
#include "game/runtime_adapter.h"
#include "net/driver_peer.h"
#include "runtime/driver/script.h"
#include <bit>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using Axis = AirLaunch::Axis;
using V = influence::Velocity;
constexpr int duration = 60, depth = s4net::horizon;
static_assert(depth == 7 && driver::PLAYERS == 2);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d failed %s\n",__LINE__,#x); std::exit(1); } } while (0)
struct Scene {
    int frame = 0, damage = 0, release = -1;
    bool moving = false;
    float kb = 0, x = 0, y = 0;
    Controls controls{};
};
Scene current;
std::array<Scene,duration> captured;
int rewound;
struct Record {
    unsigned victim, attacker;
    int damage, stun, hitlag;
    bool hit, launch;
    float x,y,vx,vy,kb;
    bool operator==(const Record&) const = default;
};
}

namespace driver {
uint64_t frame() { return current.frame; }
void capture() { captured.at(current.frame)=current; }
bool restore(uint64_t n) {
    if (n>=duration || n>=frame() || captured[n].frame!=int(n)) return false;
    current=captured[n];
    ++rewound;
    return true;
}
Step step(const Pads&) { ++current.frame; return Step::Done; }
}

namespace {
Record resolve(RuntimeAdapter& host, Scene& state, int slot, Axis axis, bool squat,
               const driver::Pads& pads, bool online) {
    const auto& attacker=pads.player[1-slot];
    Events ev{};
    ev[0].present=ev[1].present=true;
    auto& e=ev[slot];
    const int t=state.frame;
    if (state.release<0 && (attacker.buttons & os::PAD_A)) {
        // Synthetic resolver, no fighter-specific hitbox or KB curve.
        const auto dealt=host.hit_modifier(attack::Modifier::FreshBonus,9,12);
        CHECK(dealt);
        const float raw=3.f*(*dealt)+9.f+state.damage*.5f;
        const auto kb=host.hit_modifier(attack::Modifier::GlobalRage,raw,raw+15.f);
        CHECK(kb);
        e.damage=DamageTick::Impact;
        e.damage_points=int(*dealt);
        e.pre_hit=squat ? crouch::Pose::SquatWait : crouch::Pose::Other;
        e.base_knockback=*kb;
        e.resolved_knockback=crouch::knockback(e.pre_hit,*kb);
    } else if (t<state.release) {
        e.damage=DamageTick::Frozen;
        e.hitlag=true;
    } else if (t==state.release) {
        e.damage=DamageTick::Release;
        e.air_release=FighterEvents::AirRelease{state.kb,axis};
        const float speed=state.kb*.03f;
        e.velocity={axis==Axis::Right ? speed : axis==Axis::Left ? -speed : 0,
                    axis==Axis::Up ? speed : axis==Axis::Down ? -speed : 0};
    } else e.continue_launch=state.moving;
    Effects fx{};
    if (online) {
        Controls::Hitlag frozen{};
        frozen[slot]=e.hitlag;
        state.controls.push(pads,frozen);
        CHECK(host.corrected(t+1,state.controls,ev,fx));
    } else CHECK(host.tick(t,pads,ev,fx));
    const auto& f=fx[slot];
    const auto& other=fx[1-slot];
    CHECK(!other.impact && !other.launch && !other.decayed_launch && !other.hitstun_ticks);
    CHECK(bool(f.impact)==(e.damage==DamageTick::Impact));
    CHECK(bool(f.launch)==(e.damage==DamageTick::Release));
    CHECK(bool(f.decayed_launch)==e.continue_launch);
    if (f.impact) {
        state.damage+=e.damage_points;
        state.kb=f.impact->knockback;
        state.release=t+int(f.impact->hitlag);
    }
    const V v=f.launch.value_or(f.decayed_launch.value_or(V{}));
    state.moving=v!=V{};
    state.x+=v.x;
    state.y+=v.y;
    return {pads.player[slot].buttons,attacker.buttons,state.damage,f.hitstun_ticks,
            f.impact ? int(f.impact->hitlag) : 0,bool(f.impact),bool(f.launch),
            state.x,state.y,v.x,v.y,state.kb};
}

void run(const driver::Script& script,int damage,int slot,int direction,bool squat,int first) {
    constexpr Axis axes[]={Axis::Right,Axis::Left,Axis::Up,Axis::Down};
    const Axis axis=axes[direction];
    RuntimeAdapter live,straight;
    MatchSetup cfg{};
    cfg.rules={.03f,.4f,.051f,60,3,.9f,10};
    for (auto& p:cfg.players) p.flick=.7f;
    mu_net::SessionDescriptor d{};
    d.profile=Profile::Legacy;
    CHECK(live.start(d,cfg) && straight.start(d,cfg));
    current={};
    current.damage=damage;
    Scene linear=current;
    rewound=0;
    std::array<Record,duration> expect{},actual{};
    using Inputs=std::array<host::pad_wire::Bytes,2>;
    std::array<Inputs,duration> transmitted{},applied{};
    mu_net::InputTransport tx,rx;
    s4net::DriverPeer peer(slot);
    int confirmed=0;
    auto begin=[&](int n,const driver::Pads& pads) {
        CHECK(n==current.frame+1);
        for (int i:{0,1}) CHECK(host::pad_wire::pack(pads.player[i],applied.at(n-1)[i]));
        actual.at(n-1)=resolve(live,current,slot,axis,squat,pads,true);
    };
    auto confirm=[&](int n) {
        CHECK(n==++confirmed && actual.at(n-1)==expect.at(n-1));
        CHECK(applied.at(n-1)==transmitted.at(n-1));
    };
    auto tick=[&] { CHECK(peer.tick(rx,begin,[](int){},confirm)); };
    std::vector<uint8_t> packet,reply;
    auto deliver=[&](int t) {
        tx.build_commit(t*1000,packet);
        CHECK(rx.on_message(packet.data(),packet.size(),t*1000+50,reply));
    };
    for(int t=0;t<duration;++t) {
        auto pads=script.at(t);
        if(slot) std::swap(pads.player[0],pads.player[1]);
        for(int i:{0,1}) {
            auto& wire=transmitted[t][i];
            CHECK(host::pad_wire::pack(pads.player[i],wire));
            CHECK((i==slot ? rx : tx).commit(t+1,wire.data()));
        }
        expect[t]=resolve(straight,linear,slot,axis,squat,pads,false);
        ++linear.frame;
        const bool held=t>=first && t<first+depth;
        if(!held) deliver(t);
        tick();
        CHECK(confirmed==(held ? first : t+1));
        if(t==first+depth-1) {
            CHECK(actual[first]!=expect[first]);
            if(first==5) CHECK(!actual[first].hit && expect[first].hit);
            const auto stale=live.picture();
            deliver(t);
            tick();
            CHECK(confirmed==t+1 && rewound==1 && peer.counts().replayed==depth);
            RuntimeAdapter::Tints out;
            CHECK(!live.tints(stale,out) && live.tints(live.picture(),out));
            CHECK(rx.on_message(packet.data(),packet.size(),t*1000+75,reply));
            tick();
            CHECK(confirmed==t+1 && rewound==1 && peer.counts().replayed==depth);
        }
    }
    CHECK(peer.counts().rewinds==1 && peer.counts().largest==depth && confirmed==duration);
    CHECK(live.frame()==duration && driver::frame()==duration && actual==expect);
    std::printf("case %d %d %d %d %d %d %d\n",damage,slot,direction,int(squat),first,rewound,peer.counts().replayed);
    for(const auto& r:actual) {
        auto bits=[](float f){return std::bit_cast<unsigned>(f);};
        std::printf("%u %u %d %d %d %d %d %u %u %u %u %u\n",r.victim,r.attacker,r.damage,r.stun,
            r.hitlag,int(r.hit),int(r.launch),bits(r.x),bits(r.y),bits(r.vx),bits(r.vy),bits(r.kb));
    }
}
}
int main(int argc,char** argv) {
    CHECK(argc==2);
    driver::Script script;
    std::string error;
    CHECK(script.read(argv[1],error));
    std::printf("fixed-host-v1 %016llx\n",static_cast<unsigned long long>(script.id));
    for(int damage:{0,50,100}) for(int seat:{0,1}) for(int axis=0;axis<4;++axis)
        for(bool squat:{false,true}) for(int first:{5,6})
            run(script,damage,seat,axis,squat,first);
}
