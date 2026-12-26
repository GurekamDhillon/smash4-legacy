// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/influence.h"
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <type_traits>

using namespace gameplay::influence;
int checks = 0;
void check(bool truth) {
    ++checks;
    if (!truth) { std::fprintf(stderr, "DI check %d failed\n", checks); std::exit(1); }
}
constexpr double rad = std::numbers::pi / 180;
bool close(double a, double b) { return std::abs(a-b) < 2.e-5; }

int main() {
    static_assert(std::is_trivially_copyable_v<Reaction>);
    check(steer({0,0},{0,1}) == Velocity{});
    check(steer({.003f,0},{0,1}) == Velocity{.003f,0});
    check(steer({1,1},{.7f,.7f}) == Velocity{1,1});
    check(steer({1,0},{0,.28f}) == Velocity{1,0});
    check(steer({1,0},{0,-.28f}) == Velocity{1,0});
    const auto half = steer({1,0},{0,.5f});
    check(close(std::atan2(half.y,half.x),4.5*rad));
    // Cross-check against a double-precision basis rotation, independent
    // of converting the launch itself to polar coordinates.
    for (int a=0; a<360; a+=3) for(int b=0;b<360;b+=5) {
        const double x = std::cos(a*rad), y = std::sin(a*rad);
        const Stick raw{float(std::cos(b*rad)),float(std::sin(b*rad))};
        const auto s = gameplay::crouch::filtered(raw);
        const double k = x*s.y-y*s.x;
        const double d = 18*rad*k*std::abs(k);
        const auto w = steer({float(x*4),float(y*4)},raw);
        check(close(w.x,4*(x*std::cos(d)-y*std::sin(d))));
        check(close(w.y,4*(x*std::sin(d)+y*std::cos(d))));
        check(close(std::hypot(w.x,w.y),4));
    }
    Reaction r;
    r.begin({});
    check(r.tick({1,0}) == Stick{6,0});
    Reaction snapshot = r;
    auto trace = [](Reaction& state) {
        check(state.tick({1,0}) == Stick{});
        check(state.tick({}) == Stick{});
        check(state.tick({1,0}) == Stick{6,0});
        return state.release({0,1},{0,-1},{1,0});
    };
    const auto got = trace(r), replay = trace(snapshot);
    check(got.consumed && got.shift == Stick{0,-3});
    check(close(std::atan2(got.launch.y,got.launch.x),18*rad));
    check(got.shift == replay.shift && got.launch == replay.launch);
    auto second = r.release({0,1},{0,1},got.launch);
    check(!second.consumed && second.shift == Stick{} && second.launch == got.launch);
    r.begin({0,-1});
    check(r.tick({0,-1}) == Stick{});
    auto no_di = r.release({0,-1},{},{1,0},false);
    check(no_di.shift == Stick{0,-3} && no_di.launch == Velocity{1,0});
    r.begin({}); r.reset();
    check(!r.release({0,-1},{},{1,0}).consumed);
    std::printf("PASS %d trajectory, shift ordering and rewind checks\n",checks);
}
