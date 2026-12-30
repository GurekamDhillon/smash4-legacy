// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic resolver around the production gameplay and canonical pad path.
#include "game/runtime_adapter.h"
#include "game/special_callbacks.h"
#include "host/driver_pad.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
using namespace gameplay;
using Special=SpecialCallbacks;
using Phase=Special::Phase;
using Spawn=Special::Spawn;
int cases,rewinds,frames,releases,spawns,hits,recovered,expired,interrupted,reversed;
#define CHECK(...) do {if(!(__VA_ARGS__)) {std::fprintf(stderr,"case %d line %d\n",cases,__LINE__);std::exit(1);}}while(0)
struct Schedule {
    int air,variant,ready,generate,damage;
    std::vector<unsigned> windows;
    bool body() const {return generate==0;}
    int release() const {return body()?3:variant==1?8:16;}
    int spawn() const {return release()+generate-1;}
    int recovery() const {return release()+ready-1;}
    int contact() const {
        if(!body())return spawn()+2;
        for(int i=1;i<ready;++i)if(windows.at(i))return release()+i-1;
        return -1;
    }
};
enum Mode { Connect, Miss, Cancel, Follow };
struct Scene {
    Special action{};
    Controls controls{};
    int face=1,damage=0;
    float speed=0;
};
struct Row {
    Phase phase;
    unsigned age,charge,active;
    int face,damage,stun;
    float speed;
    bool released,spawned,hit,expired,recovered,turned;
    std::optional<Spawn> article;
    bool operator==(const Row&) const=default;
};
struct Config {
    Schedule s;
    int actor,face;
    bool bounce;
    Mode mode;
    int stop() const {
        if(mode==Cancel)return s.body()?s.contact()-1:s.release()-1;
        if(mode==Follow)return s.spawn()+1;
        return -1;
    }
};
enum Change { Original, Flick, Interrupt, Contact };

Row step(const Config& c,Scene& scene,RuntimeAdapter& host,int t,bool wire,Change prediction) {
    const auto& s=c.s;
    auto& action=scene.action;
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& pad=pads.player[c.actor];
    if(t>=3 && (t==3 || t<s.release()))pad.buttons=os::PAD_B;
    if(t==2)pad.left_x=c.bounce?-c.face:c.face;
    if((t==4 || t==5) && prediction!=Flick)pad.left_x=c.bounce?c.face:-c.face;
    if(prediction==Interrupt) {
        if(c.mode==Cancel || c.mode==Follow)pad.buttons&=~os::PAD_X;
        else if(t==s.recovery()-1)pad.buttons|=os::PAD_X;
    } else if(t==c.stop())pad.buttons|=os::PAD_X;
    for(auto& p:pads.player) {
        host::pad_wire::Bytes bytes;
        CHECK(host::pad_wire::pack(p,bytes) && host::pad_wire::unpack(bytes,p));
    }
    Events ev{};
    auto& a=ev[c.actor];
    auto& victim=ev[1-c.actor];
    a.present=victim.present=true;
    a.facing=scene.face;a.speed=scene.speed;
    a.reversible=true;
    if(t==2)a.special=SpecialPhase::Before;
    if(t==3 && (pad.buttons&os::PAD_B)) {
        CHECK(action.start(c.actor,bool(s.air)));
        a.special=SpecialPhase::Start;
    } else if(t>=4 && t<=5)a.special=SpecialPhase::After;
    if(pad.buttons&os::PAD_X) CHECK(action.interrupt());
    bool release=false;
    if(action.phase()==Phase::Holding) {
        if(!s.body() && (pad.buttons&os::PAD_B))CHECK(action.charge());
        else {
            CHECK(action.release(s.ready,s.generate,s.variant));
            release=true;
        }
    }
    auto pulse=action.script_tick();
    const auto mask=action.phase()==Phase::Released?s.windows.at(action.age()):0;
    const Spawn expected{c.actor,unsigned(s.variant),bool(s.air)};
    bool impact=false,despawn=false;
    // Resolver callbacks, not a claim about bullet speed or collision time.
    if(t==s.contact() && ((c.mode!=Miss)!=(prediction==Contact))) {
        if(s.body())impact=mask!=0;
        else if(action.article()) {
            CHECK(!action.hit(expected,c.actor));
            CHECK(!action.hit({1-c.actor,expected.variant,expected.airborne},1-c.actor));
            impact=action.hit(expected,1-c.actor);
            CHECK(impact && !action.hit(expected,1-c.actor));
        }
    }
    if(!s.body() && t==s.spawn()+4 && action.article()) {
        despawn=action.retire(expected);
        CHECK(despawn && !action.retire(expected));
    }
    if(impact) {
        auto damage=host.hit_modifier(attack::Modifier::FreshBonus,s.damage,s.damage+2);
        CHECK(damage && *damage==s.damage);
        victim.damage=DamageTick::Impact;
        victim.damage_points=int(*damage);
        victim.base_knockback=10.f*(*damage);
        victim.resolved_knockback=victim.base_knockback;
    }
    Effects fx{};
    if(wire) {
        scene.controls.push(pads);
        CHECK(host.corrected(t+1,scene.controls,ev,fx));
    } else CHECK(host.tick(t,pads,ev,fx));
    const auto& actor=fx[c.actor]; const auto& target=fx[1-c.actor];
    CHECK(!actor.impact && !target.reversed && bool(target.impact)==impact);
    if(target.impact) {
        CHECK(target.impact->knockback==victim.base_knockback &&
              target.impact->hitlag==3+victim.damage_points/3);
        scene.damage+=victim.damage_points;
    }
    if(actor.reversed) {scene.face=actor.facing; scene.speed=actor.speed;}
    return {action.phase(),action.age(),action.charge_ticks(),mask,scene.face,scene.damage,
        target.hitstun_ticks,scene.speed,release,pulse.spawned,impact,despawn,pulse.recovered,
        actor.reversed,action.article()};
}

void reference(const Config& c,int t,const Row& row) {
    const auto& s=c.s;
    const bool cancel=c.mode==Cancel;
    const bool stop=c.stop()>=0 && t>=c.stop();
    const bool fired=t>=s.release() && (!cancel || s.body());
    const bool owns=!s.body() && !cancel && t>=s.spawn() &&
        t<(c.mode==Miss?s.spawn()+4:s.contact());
    const bool land=!cancel && c.mode!=Miss && t>=s.contact();
    const bool ready=t>=s.recovery() && !stop;
    const Phase phase=t<3?Phase::Idle:stop?Phase::Interrupted:ready?Phase::Recovered:
        fired?Phase::Released:Phase::Holding;
    CHECK(row.phase==phase);
    CHECK(row.charge==unsigned(std::max(0,std::min(t+1,s.release()-(cancel && !s.body()))-3)));
    const int age=!fired?0:std::min(s.ready,(stop?c.stop():t+1)-s.release());
    CHECK(row.age==unsigned(age));
    CHECK(row.active==(phase==Phase::Released?s.windows.at(t-s.release()+1):0u));
    CHECK(row.released==(t==s.release() && fired));
    CHECK(row.spawned==(!s.body() && !cancel && t==s.spawn()));
    CHECK(bool(row.article)==owns);
    if(owns)CHECK(*row.article==Spawn{c.actor,unsigned(s.variant),bool(s.air)});
    CHECK(row.hit==(land && t==s.contact()));
    CHECK(row.damage==(land?s.damage:0));
    CHECK(row.stun==(land?std::max(0,s.damage*4-(t-s.contact())):0));
    CHECK(row.recovered==(ready && t==s.recovery()));
    CHECK(row.expired==(!s.body() && c.mode==Miss && t==s.spawn()+4));
    CHECK(row.turned==(t==4));
    CHECK(row.face==(t<4 || c.bounce?c.face:-c.face));
    CHECK(row.speed==(t<4?1:-1)*c.face*(s.air?2.5f:1.25f));
    ++frames;releases+=row.released;spawns+=row.spawned;hits+=row.hit;expired+=row.expired;
    recovered+=row.recovered;reversed+=row.turned;interrupted+=t==c.stop();
}

void run(const Config& c) {
    ++cases;
    MatchSetup setup{};
    setup.rules={.03f,.4f,.051f,60,3,.9f,10};
    for(auto& p:setup.players)p.flick=.7f;
    mu_net::SessionDescriptor desc{};
    desc.profile=Profile::Legacy;
    const int end=c.s.recovery()+8;
    RuntimeAdapter host;
    CHECK(host.start(desc,setup));
    Scene init{};
    init.face=c.face;init.speed=c.face*(c.s.air?2.5f:1.25f);
    auto direct=init;
    std::vector<Row> rows;
    for(int t=0;t<end;++t) {
        auto r=step(c,direct,host,t,false,Original);
        reference(c,t,r);
        rows.push_back(r);
    }
    for(auto change:{Flick,Interrupt,Contact}) {
        if(change==Contact && c.mode==Cancel)continue;
        const int start=change==Flick?2:change==Contact?c.s.contact()-1:
                        c.stop()>=0?c.stop()-1:c.s.recovery()-2;
        CHECK(host.start(desc,setup));
        auto scene=init;
        for(int t=0;t<start;++t)CHECK(step(c,scene,host,t,true,Original)==rows[t]);
        auto saved=scene;
        bool changed=false;
        for(int t=start;t<start+7;++t)changed|=step(c,scene,host,t,true,change)!=rows[t];
        CHECK(changed && host.can_restore(start));
        const auto stale=host.picture();
        scene=saved;
        for(int t=start;t<end;++t)CHECK(step(c,scene,host,t,true,Original)==rows[t]);
        RuntimeAdapter::Tints tint;
        CHECK(!host.tints(stale,tint) && host.tints(host.picture(),tint));
        ++rewinds;
    }
}
}
int main() {
    Special invalid;
    CHECK(!invalid.charge() && !invalid.start(2,false) && !invalid.interrupt());
    CHECK(invalid.start(0,false) && !invalid.start(1,true));
    CHECK(!invalid.release(4,4,1) && !invalid.release(0,0,1));
    CHECK(invalid.interrupt() && !invalid.release(4,1,1) && !invalid.charge());
    Schedule s{};
    while(std::cin>>s.air) {
        CHECK(std::cin>>s.variant>>s.ready>>s.generate>>s.damage);
        CHECK((s.air==0 || s.air==1) && s.ready>=12 && s.ready<=120 && s.damage>0 && s.damage<50);
        CHECK((s.variant==0 && s.body()) || ((s.variant==1 || s.variant==2) && s.generate==1));
        s.windows.assign(s.ready+1,0);
        for(int i=1;i<=s.ready;++i)CHECK(std::cin>>s.windows[i]);
        CHECK(s.contact()>5 && s.contact()<s.recovery()-4);
        for(int actor:{0,1})for(int face:{-1,1})for(bool bounce:{false,true})
            for(Mode mode:{Connect,Miss,Mode::Cancel,Follow}) {
                if(s.body() && mode==Follow)continue;
                run({s,actor,face,bounce,mode});
            }
    }
    CHECK(std::cin.eof() && cases);
    std::printf("%d %d %d %d %d %d %d %d %d %d\n",cases,frames,rewinds,releases,spawns,
                hits,recovered,expired,interrupted,reversed);
}
