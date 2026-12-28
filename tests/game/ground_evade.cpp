// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/ground_evade.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <array>

using namespace gameplay::evade;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
int main() {
    using R = Request;
    using W = Window;
    const float under = std::nextafter(.7f,0.f);
    for (int f : std::array{1,-1}) {
        auto query = [f](Snapshot s,float x,float y,float cx=0,float cy=0) {
            return gameplay::evade::select(s,f,x*f,y,cx*f,cy);
        };
        Snapshot g{W::Guard,3,3,false};
        CHECK(query(g,0,-.7f) == R::Spot);
        CHECK(query(g,0,-under) == R::None);
        CHECK(query(g,.7f,0) == R::Forward);
        CHECK(query(g,-.7f,0) == R::Back);
        CHECK(query(g,under,0) == R::None);
        CHECK(query(g,-under,0) == R::None);
        CHECK(query(g,.7f,-.7f) == R::Spot);
        CHECK(query(g,.7f,0,0,-.7f) == R::Spot);
        CHECK(query(g,.7f,0,-1) == R::Forward);
        CHECK(query(g,-.7f,0,1) == R::Back);
        g.age_y = 4;
        CHECK(query(g,0,-1) == R::None);
        CHECK(query(g,.7f,-.7f) == R::Forward);
        g.age_x = 4;
        CHECK(query(g,1,0) == R::None);
        CHECK(query(g,1,0,-.7f) == R::Back);
        CHECK(query(g,0,0,.7f) == R::Forward);
        CHECK(query(g,0,0,.7f,-.7f) == R::Spot);
        CHECK(query(g,0,0,under,-under) == R::None);
        CHECK(query(g,0,0,1,-.7f) == R::Spot);
        CHECK(query({W::GuardOff,0,0},1,0,1) == R::None);
        CHECK(query({W::GuardOff,0,0},1,-1) == R::Spot);
        CHECK(query({W::GuardOff},0,0,0,-1) == R::Spot);
        CHECK(query({W::Wait,0,0},0,-1) == R::None);
        CHECK(query({W::Wait,0,3,true},0,-.7f) == R::Spot);
        CHECK(query({W::Wait,0,4,true},1,-1,1,-1) == R::None);
        CHECK(query({W::None,0,0,true},1,-1,1,-1) == R::None);
        CHECK(query({static_cast<W>(99)},0,0,1,-1) == R::None);
        CHECK(query(g,0,0,1.1f) == R::None);
        CHECK(query(g,std::numeric_limits<float>::quiet_NaN(),0,1) == R::None);
        CHECK(gameplay::evade::select(g,0,0,0,1,0) == R::None);
    }
    std::puts("PASS ground evade action slots, stick boundaries, priorities and both facings");
}
