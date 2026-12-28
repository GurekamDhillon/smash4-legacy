// SPDX-License-Identifier: GPL-3.0-or-later
// PLAN section 9, TECHNIQUES.md and tests/host/peer_controls.cpp.
// Scripted fighter eligibility, never a suggested frame count for a fighter.
// A late reversal must pass through untouched. The ordinary turn itself
// belongs to the title and is deliberately outside this test.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using Turns = std::array<Turn,2>;
enum class Follow { Late, Hold, Neutral, Jump, Grab, Interrupted };
constexpr int ticks = 6;
unsigned corrections = 0;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

void scenario(int first, int remote, int early, Follow follow, bool stock) {
    MatchSetup setup{};
    setup.rules.air_dodge_speed = 3;
    setup.rules.air_dodge_decay = .9f;
    setup.rules.air_dodge_landing_lag = 10;
    for (auto& p : setup.players) {
        p.flick = .7f;
        p.neutral = .2f;
        p.jump_buttons = os::PAD_X;
        p.grab_buttons = os::PAD_ZR;
    }
    mu_net::SessionDescriptor session;
    session.profile = stock ? Profile::Vanilla : Profile::Legacy;
    RuntimeAdapter linear, peer;
    CHECK(linear.start(session,setup) && peer.start(session,setup));
    Controls pushed, saved;
    const auto direction = [=](int i) { return i ? -first : first; };
    const auto last = [=](int i) { return i == early ? 2 : 3; };
    const auto response = [=](int i) { return i == remote ? follow : Follow::Late; };
    auto step = [&](int n, bool guess, bool corrected) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        Events events{};
        for (int i : {0,1}) {
            auto& e = events[i];
            auto& p = pads.player[i];
            const int face = direction(i), end = last(i);
            const int prior = n > 0 ? std::min(n-1,end) : 0;
            e.present = true;
            e.facing = prior % 2 ? -face : face;
            e.can_turn = n == 1;
            e.can_extend_dash = n >= 2 && n <= end;
            e.can_pivot = e.can_pivot_grab = e.can_jump = n <= end+1;
            e.speed = e.facing * 2.5f;
            if (n <= end) p.left_x = n % 2 ? -face : face;
            else if (response(i) == Follow::Late) p.left_x = -e.facing;
            else if (response(i) == Follow::Hold) p.left_x = e.facing;
            else if (n == end+1) {
                if (response(i) == Follow::Jump) p.buttons = os::PAD_X;
                if (response(i) == Follow::Grab) p.buttons = os::PAD_ZR;
                if (response(i) == Follow::Interrupted) e.hitlag = true;
            }
            // Last confirmed sample at tick 1 was a reverse dash. Predict
            // it held, including its resulting facing, until correction.
            if (guess && i == remote && n >= 2) {
                p.left_x = -face;
                p.buttons = 0;
                e.facing = -face;
                e.speed = -face * 2.5f;
            }
        }
        Effects out{};
        if (corrected) {
            pushed.push(pads,{events[0].hitlag,events[1].hitlag});
            CHECK(peer.corrected(n+1,pushed,events,out));
        } else CHECK(linear.tick(n,pads,events,out));
        Turns result{};
        for (int i : {0,1}) {
            const auto& f = out[i];
            Turn want = Turn::None;
            if (!stock && !(guess && i == remote && n >= 2)) {
                if (n >= 1 && n <= last(i)) want = Turn::ReverseDash;
                if (n == last(i)+1) {
                    if (response(i) == Follow::Neutral) want = Turn::PivotSlide;
                    if (response(i) == Follow::Jump) want = Turn::ReverseJump;
                    if (response(i) == Follow::Grab) want = Turn::PivotGrab;
                }
            }
            CHECK(f.turn == want);
            CHECK(!f.dacus && !f.reversed && !f.press.buttons);
            if (want == Turn::PivotGrab)
                CHECK(f.facing == events[i].facing && f.speed == events[i].speed);
            result[i] = f.turn;
        }
        return result;
    };
    std::array<Turns,ticks> expected{};
    for (int n=0; n<ticks; ++n) expected[n] = step(n,false,false);
    if (stock) {
        CHECK(linear.restore(2));
        for (int n=2; n<ticks; ++n) CHECK(step(n,false,false)==expected[n]);
        return;
    }
    for (int n=0; n<ticks; ++n) {
        if (n==2) saved = pushed;
        const auto predicted = step(n,true,true);
        CHECK(predicted[1-remote] == expected[n][1-remote]);
        if (n==2) CHECK(predicted[remote] != expected[n][remote]);
    }
    const auto discarded = peer.picture();
    pushed = saved;
    for (int n=2; n<ticks; ++n) CHECK(step(n,false,true)==expected[n]);
    CHECK(peer.frame()==linear.frame());
    RuntimeAdapter::Tints tints;
    CHECK(!peer.tints(discarded,tints));
    ++corrections;
}
} // namespace
int main() {
    for (int face : {-1,1}) for (int port : {0,1}) for (int early : {0,1})
        for (auto follow : {Follow::Late,Follow::Hold,Follow::Neutral,Follow::Jump,
                            Follow::Grab,Follow::Interrupted})
            for (bool stock : {false,true}) scenario(face,port,early,follow,stock);
    CHECK(corrections==48);
    std::printf("PASS %u two-seat corrected dash traces plus Vanilla replay controls (scripted)\n",corrections);
}
