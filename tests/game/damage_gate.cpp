// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic damage callbacks. No real fighter bindings or device claims.
#include "../../game/runtime_adapter.h"
#include "../../host/driver_pad.h"
#include "../../host/subframe.h"
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {
using namespace gameplay;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
bool close(float actual, double expected) { return std::abs(actual-expected) < 2.e-6; }

// The network transports a square of independent axes. Radially restrict
// only the simulation input. Use doubles here as an independent oracle.
void grid() {
    for (int x=-100;x<=100;++x) for (int y=-100;y<=100;++y) {
        host::pad_wire::Values keys{3,0,{x,y,-y,x}};
        host::pad_wire::Bytes wire{};
        os::Pad pad{};
        CHECK(host::pad_wire::encode(keys,wire) && host::pad_wire::unpack(wire,pad));
        const crouch::Stick main{pad.left_x,pad.left_y}, secondary{pad.right_x,pad.right_y};
        const double radius=std::hypot(double(x),double(y));
        const double scale=radius>100 ? radius : 100.;
        const auto axis=[&](int n) {return std::abs(n)>.28*scale ? n/scale : 0.;};
        const double u=axis(x), v=axis(y);
        const bool eligible=std::hypot(u,v)>=.7;
        const auto gate=crouch::filtered(main);
        CHECK(close(gate.x,u) && close(gate.y,v));
        influence::Reaction r;
        r.begin({});
        const auto sdi=r.tick(main);
        CHECK(close(sdi.x,eligible ? 6*u : 0) && close(sdi.y,eligible ? 6*v : 0));
        CHECK(r.tick(main)==crouch::Stick{});
        const auto out=r.release(main,secondary,{.8f,.6f});
        CHECK(out.consumed && close(out.shift.x,eligible ? -3*v : 0) && close(out.shift.y,eligible ? 3*u : 0));
        const double k=.8*v-.6*u, angle=k*std::abs(k)*std::numbers::pi/10.;
        CHECK(close(out.launch.x,.8*std::cos(angle)-.6*std::sin(angle)));
        CHECK(close(out.launch.y,.6*std::cos(angle)+.8*std::sin(angle)));
        CHECK(!r.release(main,secondary,{1,0}).consumed);
    }
}

void early_edges() {
    using namespace host::subframe;
    for(int stick:{0,2}) for(int axis:{0,1}) for(int a:{-1,1}) for(int b:{-1,1}) {
        Values left{3};
        left.axes[stick+axis]=99*a;
        left.axes[stick+1-axis]=29*b;
        Values right=left;
        right.axes[stick+axis]=100*a;
        Values previous=left;
        previous.axes[stick+axis]=98*a;
        CHECK(!crossed(previous,left));
        CHECK(crossed(left,right) && crossed(right,left));
        Bytes x{},y{};
        CHECK(encode(left,x) && encode(right,y));
        Stream stream;
        CHECK(stream.committed(1,1,x));
        int count=0;
        auto send=[&](int tick,const Bytes& pad) {
            CHECK(tick==2 && pad==(count%2 ? x : y));
            ++count;
            return true;
        };
        // At one microsecond apart ordinary analog updates are throttled.
        for(unsigned i=1;i<=4;++i)
            CHECK(stream.observe({1,2,i,i},i%2 ? y : x,send)==Result::Sent);
        CHECK(count==4);
    }
}

void replay(int seat,int sign,bool stock) {
    RuntimeAdapter adapter;
    MatchSetup setup{};
    setup.rules={.03f,.4f,.051f,60,3,.9f,10};
    for(auto& p:setup.players)p.flick=.7f;
    mu_net::SessionDescriptor session{};
    session.profile=stock ? Profile::Vanilla : Profile::Legacy;
    CHECK(adapter.start(session,setup));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events events{};
    for(auto& e:events)e.present=true;
    auto& e=events[seat];
    auto& pad=pads.player[seat];
    Controls controls{};
    Effects effects{};
    const auto& victim=effects[seat];
    auto step=[&](int n) {
        if(stock)CHECK(adapter.tick(n,pads,events,effects));
        else {
            Controls::Hitlag lag{};
            lag[seat]=e.hitlag;
            controls.push(pads,lag);
            CHECK(adapter.corrected(n+1,controls,events,effects));
            const auto& wire=controls.buttons[seat].live();
            CHECK(wire.left_x==pad.left_x && wire.right_y==pad.right_y);
        }
        CHECK(!effects[1-seat].launch && effects[1-seat].shift==crouch::Stick{});
    };
    e.damage=DamageTick::Impact;
    e.damage_points=12;
    e.hitlag=true;
    step(0);
    const auto start=controls;
    influence::Velocity exact{};
    // Replace the neutral prediction with a full diagonal in either direction.
    for(int pass=stock?1:0;pass<=(stock?1:2);++pass) {
        controls=start;
        for(int n=1;n<=7;++n) {
            pad.left_x=pass ? -sign : 0;
            pad.left_y=pass ? sign : 0;
            pad.right_x=pad.right_y=pass ? sign : 0;
            e.hitlag=n<7;
            e.damage=n<7 ? DamageTick::Frozen : DamageTick::Release;
            e.can_sdi=e.can_steer=e.secondary_available=true;
            e.velocity={1,1};
            step(n);
            if(stock) {
                CHECK(!victim.launch && !victim.impact && victim.shift==crouch::Stick{});
                continue;
            }
            const double shift=pass ? (n==1?6:n==7?3:0)*sign/std::sqrt(2.) : 0.;
            CHECK(close(victim.shift.x,n==1 ? -shift : shift) && close(victim.shift.y,shift));
            CHECK(victim.launch.has_value()==(n==7));
            if(n==7) {
                const double angle=pass ? sign*std::numbers::pi/10. : 0.;
                CHECK(close(victim.launch->x,std::cos(angle)-std::sin(angle)));
                CHECK(close(victim.launch->y,std::cos(angle)+std::sin(angle)));
                if(pass==2)CHECK(exact==*victim.launch);
                else exact=*victim.launch;
            }
        }
    }
}
}
int main() {
    for(int seat:{0,1})for(int sign:{-1,1})for(bool stock:{false,true})replay(seat,sign,stock);
    grid();
    early_edges();
    std::puts("PASS 40401 wire vectors, 64 priority sends, both seats and profiles, 8 seven-frame corrections");
}
