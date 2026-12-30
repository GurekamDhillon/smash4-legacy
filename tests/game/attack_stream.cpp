// SPDX-License-Identifier: GPL-3.0-or-later
// Local command stream, synthetic translation-only bones and spherical hurt
// volumes. No inferred title contacts, bone poses or knockback formulas.
#include "../../game/attack_timeline.h"
#include "../../game/runtime_adapter.h"
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace gameplay;
using namespace gameplay::timeline;
#define CHECK(x) do { if (!(x)) { std::cerr<<"failed line "<<__LINE__<<'\n'; std::exit(1); } } while (0)

static Point translate(Point p,unsigned bone,int side) {
    return {p.x+side*2,p.y+(bone%3),p.z+side};
}
static Volume pose(const Command& c,int side) {
    return {translate(c.local.a,c.bone,side),translate(c.local.b,c.bone,side),c.local.radius};
}
static void replay(const std::vector<Command>& script,const Command& source,int seat) {
    RuntimeAdapter sim;
    MatchSetup setup{};
    setup.rules={.03f,.4f,.051f,60,3,.9f,10};
    for (auto& p:setup.players) p.flick=.7f;
    mu_net::SessionDescriptor profile{};
    profile.profile=Profile::Legacy;
    CHECK(sim.start(profile,setup));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Effects fx{};
    // Alternate predicted miss, corrected contact and restored miss across
    // the same seven ticks, resolving the selected slot from its script.
    const int side=seat?1:-1;
    for (int branch=0;branch<3;++branch) {
        if (branch) CHECK(sim.restore(0));
        for (int i=0;i<7;++i) {
            const unsigned t=source.tick+i;
            auto state=at(script,t);
            CHECK(state);
            auto box=state->slots[source.slot];
            Events events{};
            auto& e=events[seat];
            e.present=true;
            if (!i) {
                CHECK(box==&source);
                auto world=pose(*box,side);
                Point center=world.a;
                if (branch!=1) center.x+=10000;
                auto hit=overlaps(world,center,1);
                CHECK(hit&&*hit==(branch==1));
                if (*hit) {
                    auto value=sim.hit_modifier(attack::Modifier::FreshBonus,box->damage,box->damage+1);
                    CHECK(value&&*value==box->damage);
                    e.damage=DamageTick::Impact;
                    e.damage_points=int(*value);
                    e.base_knockback=48;
                    e.resolved_knockback=48;
                }
            } else if (i==1&&branch==1) e.damage=DamageTick::Interrupt;
            CHECK(sim.tick(sim.frame(),pads,events,fx));
            CHECK(bool(fx[seat].impact)==(!i&&branch==1));
            CHECK(!fx[1-seat].impact);
        }
    }
}
int main(){
    Volume tube{{0,0,0},{8,0,0},1};
    CHECK(overlaps(tube,{3,2,0},1)==true);
    CHECK(overlaps(tube,{3,2.01,0},1)==false);
    CHECK(overlaps(tube,{-2,0,0},1)==true);
    CHECK(overlaps(tube,{11,0,0},1)==false);
    CHECK(!overlaps(tube,{NAN,0,0},1));
    Command bad{2,Op::Remove};
    CHECK(!at(std::span(&bad,1),2));
    std::vector<Command> invalid{{2,Op::Clear},{1,Op::Clear}};
    CHECK(!at(invalid,1));
    std::vector<Command> changes{
        {2,Op::Place,1,9,tube,8}, {2,Op::Place,2,1,tube,9},
        {3,Op::Place,1,9,tube,7}, {3,Op::Remove,2}, {5,Op::Clear}
    };
    CHECK(at(changes,1)->size==0);
    CHECK(at(changes,3)->size==1&&at(changes,3)->slots[1]==&changes[2]);
    CHECK(at(changes,5)->size==0);
    CHECK(at(changes,2)->size==2&&at(changes,2)->slots[1]==&changes[0]);
    CHECK(at(changes,4)->slots[2]==nullptr);
    changes[0].slot=64;
    CHECK(!at(changes,2));
    changes[0].slot=1;
    changes[0].local.radius=0;
    CHECK(!at(changes,2));
    unsigned n;
    CHECK(std::cin>>n&&n>0&&n<=4096);
    while(n--){
        unsigned len,last;
        CHECK(std::cin>>len>>last&&len>0&&len<=4096&&last>0&&last<=1024);
        std::vector<Command> script(len);
        for(auto& c:script){
            int op;
            CHECK(std::cin>>c.tick>>op&&op>=0&&op<=2&&c.tick<=last);
            c.op=static_cast<Op>(op);
            if(op!=2) CHECK(std::cin>>c.slot);
            if(!op){
                auto& v=c.local;
                CHECK(std::cin>>c.bone>>c.damage>>v.radius>>v.a.x>>v.a.y>>v.a.z>>v.b.x>>v.b.y>>v.b.z);
            }
        }
        const Command* first=nullptr;
        for(unsigned t=1;t<=last;++t){
            auto state=at(script,t);
            CHECK(state);
            std::cout<<state->size;
            for(auto* c:state->slots)if(c){
                if(!first&&c->damage>=1&&c->damage<=100&&std::floor(c->damage)==c->damage)first=c;
                unsigned mask=0;
                for(int side:{-1,1}) for(int y:{-6,0,6}) for(int z:{-9,-3,0,3,9}){
                    auto hit=overlaps(pose(*c,side),{0.,double(y),double(z)},1.5);
                    CHECK(hit);
                    mask=mask*2+*hit;
                }
                std::cout<<' '<<c->slot<<' '<<(c-script.data())<<' '<<mask;
            }
            std::cout<<'\n';
        }
        if(first)for(int seat:{0,1})replay(script,*first,seat);
        std::cout<<(first?"replayed":"skipped")<<'\n';
    }
    std::cin>>std::ws;
    CHECK(std::cin.eof());
}
