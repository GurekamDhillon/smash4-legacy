// SPDX-License-Identifier: GPL-3.0-or-later
// Offline two-seat transport and corrected gameplay. Contact, eligibility,
// cardinal launch, hitlag duration and damage inputs are controlled here.
#include "game/grab_callbacks.h"
#include "game/runtime_adapter.h"
#include "net/driver_peer.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <iostream>

namespace {
using namespace gameplay;
using Grip=GrabCallbacks;
using State=Grip::State;
using Pulse=Grip::Pulse;
using Direction=Grip::Direction;
using V=influence::Velocity;
int runs, tickno, confirmedRows, rewinds, replays, pummels, releases, escapes;
#define CHECK(...) do { if(!(__VA_ARGS__)) { std::fprintf(stderr,"case %d tick %d line %d\n",runs,tickno,__LINE__); std::exit(1); } } while(0)
constexpr int depth=s4net::horizon;
static_assert(depth==7);
constexpr V axes[]={{1,0},{-1,0},{0,1},{0,-1}};
struct Case {
    int pStart,pEnd,command,dir;
    int decision() const {return 10+pEnd;}
    int release() const {return decision()+command-1;}
    bool escape() const {return dir==4;}
};
struct Scene {
    int frame=0,damage=0;
    Grip grip{};
    Controls controls{};
    float kb=0;
    V position{};
};
struct Observation {
    State state;
    Grip::Entry entry;
    Direction direction;
    Pulse pulse;
    V speed,position;
    int damage,stun;
    uint32_t attack,defend;
    bool operator==(const Observation&) const=default;
};
Scene scene,slots[depth+2];
int restores;
}
namespace driver {
uint64_t frame(){return scene.frame;}
void capture(){slots[frame()%(depth+2)]=scene;}
bool restore(uint64_t n){
    const auto& s=slots[n%(depth+2)];
    if(n>=frame() || n!=uint64_t(s.frame))return false;
    scene=s;
    ++restores;
    return true;
}
Step step(const Pads&){++scene.frame;return Step::Done;}
}
namespace {
Observation advance(Scene& s,RuntimeAdapter& engine,const Case& c,int actor,
                    const driver::Pads& pads,bool corrected) {
    const int victim=1-actor;
    auto& g=s.grip;
    Events ev{};
    auto& a=ev[actor];auto& v=ev[victim];
    a.present=v.present=true;
    a.eligible_press=g.state()==State::Idle?os::PAD_ZR:g.state()==State::Held?os::PAD_A:0;
    v.eligible_press=g.state()==State::Held?os::PAD_X:0;
    // Command 1 is the selection tick. Here every supplied throw starts
    // later. Peek only into the checkpointed action to schedule the fixture's
    // pre-release impact. Never infer a connection from a naked stick.
    Grip future=g;
    const bool release=future.advance()==Pulse::Release;
    if(release) {
        v.damage=DamageTick::Release;
        v.can_steer=true;
        V unit=axes[int(g.direction())];
        v.velocity={unit.x*(s.kb*.03f),unit.y*(s.kb*.03f)};
        v.air_release=FighterEvents::AirRelease{s.kb,AirLaunch::Axis::Directional};
    } else if(future.advance()==Pulse::Release) {
        v.damage=DamageTick::Impact;
        v.damage_points=9;
        v.hitlag_multiplier=.2f;
        v.base_knockback=60.f+s.damage;
        v.resolved_knockback=v.base_knockback;
    } else if(g.state()==State::Released) v.continue_launch=true;
    Effects fx{};
    if(corrected) {
        s.controls.push(pads);
        CHECK(engine.corrected(s.frame+1,s.controls,ev,fx));
    } else CHECK(engine.tick(s.frame,pads,ev,fx));
    const auto& atk=fx[actor]; const auto& def=fx[victim];
    const auto& pad=pads.player[actor];
    CHECK(!atk.launch && !atk.impact && !atk.decayed_launch);
    if(atk.press.buttons==os::PAD_ZR) {
        auto kind=pad.left_x>.75f?Grip::Entry::Running:Grip::Entry::Standing;
        CHECK(g.contact(kind));
    } else if(def.press.buttons==os::PAD_X) {
        CHECK(g.escape());
    } else if(atk.press.buttons==os::PAD_A) {
        CHECK(g.pummel(c.pStart,c.pEnd));
    } else if(g.state()==State::Held && (pad.left_x || pad.left_y)) {
        Direction aim=pad.left_y>0 ? Direction::Up : pad.left_y<0 ? Direction::Down :
                      pad.left_x<0 ? Direction::Back : Direction::Forward;
        CHECK(g.windup(aim,c.command));
    }
    const auto pulse=g.advance();
    if(pulse==Pulse::Pummel) {
        auto value=engine.hit_modifier(attack::Modifier::FreshBonus,2,3);
        CHECK(value);
        s.damage+=int(*value);
    }
    if(def.impact) {
        CHECK(def.impact->hitlag==1);
        s.kb=def.impact->knockback;
    }
    CHECK(bool(def.launch)==(pulse==Pulse::Release));
    if(def.launch)s.damage+=9;
    V speed=def.launch.value_or(def.decayed_launch.value_or(V{}));
    s.position.x+=speed.x;s.position.y+=speed.y;
    return {g.state(),g.entry(),g.direction(),pulse,speed,s.position,s.damage,
            def.hitstun_ticks,atk.press.buttons,def.press.buttons};
}

// Scalar expectation derives script offsets independently of the event clock.
void verify(const Case& c,int t,const Observation& o,bool running,bool di,int initial) {
    CHECK(o.attack==(t==2?os::PAD_ZR:t==5 && c.pStart?os::PAD_A:0u));
    CHECK(o.defend==(c.escape() && t==c.decision()?os::PAD_X:0u));
    const int pummel=5+c.pStart-1;
    const bool connected=c.pStart && t>=pummel;
    const int after=t-c.release();
    const bool thrown=!c.escape() && after>=0;
    CHECK(o.damage==initial+2*connected+9*thrown);
    CHECK((o.pulse==Pulse::Pummel)==(connected && t==pummel));
    CHECK((o.pulse==Pulse::Release)==(thrown && after==0));
    if(t>=2)CHECK(o.entry==(running?Grip::Entry::Running:Grip::Entry::Standing));
    State expected=t<2 ? State::Idle :
        t>=c.decision() ? (c.escape()?State::Escaped:thrown?State::Released:State::Windup) :
        c.pStart && t>=5 && t<5+c.pEnd-2?State::Pummel:State::Held;
    CHECK(o.state==expected);
    if(!c.escape() && t>=c.decision())CHECK(int(o.direction)==c.dir);
    const int kb=60+initial+2*(c.pStart>0);
    CHECK(o.stun==(!c.escape() && after>=-1?int(kb*.4)-std::max(after,0):0));
    if(!thrown)CHECK(o.position==V{} && o.speed==V{});
    else {
        const double theta=di?std::numbers::pi/10.:0;
        auto a=axes[c.dir];
        const double x=a.x*std::cos(theta)-a.y*std::sin(theta);
        const double y=a.x*std::sin(theta)+a.y*std::cos(theta);
        const double speed=kb*.03-.051*after;
        const double travel=(after+1)*(kb*.03-.051*after/2);
        CHECK(std::abs(o.speed.x-x*speed)<2e-5 && std::abs(o.speed.y-y*speed)<2e-5);
        CHECK(std::abs(o.position.x-x*travel)<2e-4 && std::abs(o.position.y-y*travel)<2e-4);
    }
}

void run(Case c,int actor,bool running,bool delayedVictim) {
    ++runs;
    int victim=1-actor;
    int remote=delayedVictim?victim:actor;
    const int first=c.escape()?c.decision():delayedVictim?c.release():2;
    const int end=c.release()+depth;
    CHECK(end<128 && c.command>=2);
    const int initial=running?50:0;
    scene={};scene.damage=initial;restores=0;
    Scene direct=scene;
    RuntimeAdapter linear,predicted;
    mu_net::SessionDescriptor profile{};
    profile.profile=Profile::Legacy;
    MatchSetup cfg{};
    cfg.rules={.03f,.4f,.051f,60,3,.9f,10};
    for(auto& f:cfg.players) f.flick=.7f;
    CHECK(linear.start(profile,cfg) && predicted.start(profile,cfg));
    mu_net::InputTransport tx,rx;
    s4net::DriverPeer peer(1-remote);
    std::vector<Observation> reference(end),actual(end);
    int pub=0;
    auto begin=[&](int n,const driver::Pads& pads) {
        CHECK(scene.frame==n-1);
        actual.at(n-1)=advance(scene,predicted,c,actor,pads,true);
    };
    auto confirm=[&](int n) {
        CHECK(n==++pub && actual.at(n-1)==reference.at(n-1));
        const auto& r=actual[n-1];
        verify(c,n-1,r,running,delayedVictim,initial);
        pummels+=r.pulse==Pulse::Pummel;
        releases+=r.pulse==Pulse::Release;
        escapes+=r.state==State::Escaped && n-1==c.decision();
        ++confirmedRows;
    };
    auto step=[&]{CHECK(peer.tick(rx,begin,[](int){},confirm));};
    std::vector<uint8_t> packet,reply;
    auto deliver=[&](int t) {
        tx.build_commit(1000*t,packet);
        CHECK(rx.on_message(packet.data(),packet.size(),1000*t+50,reply));
    };
    for(int t=0;t<end;++t) {
        tickno=t;
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        auto& a=pads.player[actor];auto& v=pads.player[victim];
        if(running && t>=1 && t<=2)a.left_x=1;
        if(t==2)a.buttons=os::PAD_ZR;
        if(t==5 && c.pStart)a.buttons=os::PAD_A;
        if(t==c.decision()) {
            const V dir=axes[c.escape()?0:c.dir];
            a.left_x=dir.x;a.left_y=dir.y;
            if(c.escape())v.buttons=os::PAD_X;
        }
        if(!c.escape() && t==c.release() && delayedVictim) {
            v.left_x=-axes[c.dir].y;v.left_y=axes[c.dir].x;
        }
        for(int i:{0,1}) {
            host::pad_wire::Bytes wire;
            CHECK(host::pad_wire::pack(pads.player[i],wire));
            CHECK((i==remote?tx:rx).commit(t+1,wire.data()));
        }
        reference[t]=advance(direct,linear,c,actor,pads,false);
        ++direct.frame;
        const bool held=t>=first && t<first+depth;
        if(!held)deliver(t);
        step();
        CHECK(pub==(held?first:t+1));
        if(t==first+depth-1) {
            CHECK(actual[first]!=reference[first]);
            if(c.escape())CHECK(actual[first].state==State::Windup);
            else if(delayedVictim)CHECK(actual[first].speed!=reference[first].speed);
            else CHECK(actual[first].state==State::Idle);
            auto discarded=predicted.picture();
            deliver(t);step();
            CHECK(pub==t+1 && restores==1);
            RuntimeAdapter::Tints out;
            CHECK(!predicted.tints(discarded,out));
            CHECK(rx.on_message(packet.data(),packet.size(),1000*t+75,reply));
            step();
            CHECK(pub==t+1 && restores==1);
        }
    }
    CHECK(actual==reference && pub==end && peer.counts().rewinds==1 &&
          peer.counts().largest==depth && peer.counts().replayed==depth);
    rewinds+=peer.counts().rewinds;replays+=peer.counts().replayed;
}
}

int main() {
    Grip invalid;
    CHECK(!invalid.pummel(2,3) && !invalid.windup(Direction::Down,4));
    CHECK(invalid.contact(Grip::Entry::Standing) && !invalid.contact(Grip::Entry::Standing));
    CHECK(!invalid.pummel(0,1) && !invalid.pummel(1,1) && !invalid.windup(Direction::Down,0));
    CHECK(invalid.pummel(2,4) && invalid.advance()==Pulse::None && invalid.escape());
    CHECK(invalid.advance()==Pulse::None && !invalid.windup(Direction::Forward,1));
    Case c{};
    while(std::cin >> c.pStart) {
        CHECK(std::cin >> c.pEnd >> c.command >> c.dir);
        CHECK(c.dir>=0 && c.dir<=4 && c.command>=2 && c.command<=90);
        CHECK((!c.pStart && !c.pEnd) || (c.pStart>0 && c.pEnd>c.pStart && c.pEnd<25));
        for(int actor:{0,1})for(bool running:{false,true}) {
            if(!c.escape())run(c,actor,running,false);
            run(c,actor,running,true);
        }
    }
    CHECK(std::cin.eof() && runs);
    std::printf("%d %d %d %d %d %d %d\n",runs,confirmedRows,rewinds,replays,pummels,releases,escapes);
}
