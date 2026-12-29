// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -O1 -Wall -Wextra -Werror -ffp-contract=off -Iruntime/ppc tests/host/support_rewind.cpp net/input_transport.cpp -o build/support_rewind.exe
// In-memory host integration. The fixture supplies action windows and a
// static support line. No guest stage resolver, animation clock or renderer.
#include "../../game/ledge.h"
#include "../../game/runtime_adapter.h"
#include "../../net/driver_peer.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
constexpr int last = 1 + s4net::horizon;
int cases, published, rewinds;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"case %d line %d: %s\n",cases,__LINE__,#__VA_ARGS__); std::exit(1); } } while(0)

enum class Route { Floor, EdgeMiss, Interrupt, Ledge, Slide };
struct Trial { Route route; int slot, side; double slope; bool platform; };
struct Sample {
    double x = 0, y = 0;
    bool supported = false, dropped = false, jumped = false;
    unsigned cooldown = 0;
    DodgeLanding landing = DodgeLanding::None;
    float speed = 0, lag = 0;
    int stun = 0;
    crouch::Stick shift{};
    std::optional<influence::Velocity> dodge, launch;
    bool operator==(const Sample&) const = default;
};

struct Run {
    Trial t{};
    RuntimeAdapter adapter;
    std::array<Sample,last+1> trace{};
    void start(Trial trial) {
        t = trial;
        trace = {};
        MatchSetup cfg{};
        cfg.rules = {.03f, .4f, .051f, 60, 3, .9f, 10};
        for (auto& p : cfg.players) {
            p.flick = .7f;
            p.neutral = .2f;
            p.jump_buttons = os::PAD_X;
            p.stats.max_jumps = 2;
            p.stats.air_jump_h_multiplier = 1.5f;
            p.stats.jump_v_initial_velocity = 4;
            p.stats.air_jump_v_multiplier = .75f;
        }
        mu_net::SessionDescriptor desc;
        desc.profile = Profile::Legacy;
        CHECK(adapter.start(desc,cfg));
    }
    void step(const driver::Pads& pads) {
        const int n = int(adapter.frame()) + 1;
        const auto& p = pads.player[t.slot];
        const auto& prev = trace[n-1];
        auto& sample = trace[n];
        sample = {};
        Events events{};
        events[0].present = events[1].present = true;
        auto& e = events[t.slot];
        e.facing = t.side;
        const bool ledge_run = t.route == Route::Ledge;
        if (t.route == Route::Slide) {
            if (n == 1) {
                e.damage = DamageTick::Impact;
                e.resolved_knockback = 20.f;
            } else if (n == 2) {
                e.damage = DamageTick::Release;
                e.velocity = {.6f*t.side,0};
            }
        } else if (ledge_run && n <= 2) {
            auto wait = ledge::enter(0);
            wait.armed = n == 2 && prev.supported;
            ledge::Input input{};
            input.facing = t.side;
            input.main = {p.left_x,p.left_y,std::atan2(p.left_y,std::abs(p.left_x))};
            const auto request = ledge::choose(wait,input);
            CHECK(request);
            sample.supported = wait.armed && request->action == ledge::Action::Wait;
            sample.dropped = request->action == ledge::Action::Drop;
            ledge::Cooldown lock;
            if (request->releases_with_cooldown()) lock.release();
            sample.cooldown = lock.remaining;
        } else if (ledge_run && n == 3) {
            if (prev.dropped && (p.buttons & os::PAD_X))
                e.basic_air_jump = {1,FighterEvents::JumpSource::Buttons};
        } else if (n == (ledge_run ? 4 : 2) && (!ledge_run || prev.jumped)) {
            e.dodge = DodgeTick::Begin;
            e.can_dodge = true;
            e.origin = ledge_run ? DodgeOrigin::Airborne : DodgeOrigin::JumpTakeoff;
            sample.x = ledge_run ? prev.x : t.side*(t.route == Route::EdgeMiss ? 9.75 : 9.25);
            sample.y = ledge_run ? prev.y : t.slope*sample.x + .5;
        } else if (n == (ledge_run ? 5 : 3) && prev.dodge) {
            // Intersect point motion with y=slope*x. Only a descending
            // crossing inside the finite segment can request a landing.
            e.dodge = t.route == Route::Interrupt ? DodgeTick::Interrupt : DodgeTick::Hold;
            const double descent = t.slope*prev.dodge->x - prev.dodge->y;
            if (descent > 0 && e.dodge == DodgeTick::Hold) {
                const double portion = (prev.y-t.slope*prev.x)/descent;
                const double x = prev.x + portion*prev.dodge->x;
                if (portion >= 0 && portion <= 1 && std::abs(x) <= 10) {
                    sample.x = x;
                    sample.y = t.slope*x;
                    sample.supported = true;
                    e.contact = t.platform ? DodgeContact::LandPlatform : DodgeContact::LandFloor;
                }
            }
        }
        Effects effects{};
        CHECK(adapter.tick(n-1,pads,events,effects));
        const auto& f = effects[t.slot];
        const auto& other = effects[1-t.slot];
        CHECK(!other.dodge_velocity && !other.launch && !other.air_jump && !other.hitstun_ticks);
        CHECK(other.contact.kind == DodgeLanding::None && !f.defense.contact);
        sample.dodge = f.dodge_velocity;
        sample.landing = f.contact.kind;
        sample.speed = f.contact.ground_speed;
        sample.lag = f.contact.lag;
        sample.stun = f.hitstun_ticks;
        sample.launch = f.launch;
        sample.shift = f.shift;
        if (f.air_jump) {
            CHECK(f.air_jump->used == 2);
            sample.jumped = true;
            sample.x = -11.*t.side + f.air_jump->velocity.vx;
            sample.y = -1. + f.air_jump->velocity.vy;
        }
        if (ledge_run && n > 2) {
            ledge::Cooldown lock{prev.cooldown};
            lock.advance();
            sample.cooldown = lock.remaining;
        }
        if (t.route == Route::Slide && n == 2) {
            sample.x = t.side*8.5 + f.shift.x;
            sample.supported = std::abs(sample.x) <= 10;
        }
    }
} predicted, straight;
}

namespace driver {
uint64_t frame() { return predicted.adapter.frame(); }
// RuntimeAdapter::tick already snapshots its full state. Contact inputs
// are rebuilt from the preceding entry and overwritten on every pass.
void capture() {}
bool restore(uint64_t n) { return predicted.adapter.restore(n); }
Step step(const Pads& pads) { predicted.step(pads); return Step::Done; }
}

namespace {
void compare(Trial t) {
    ++cases;
    straight.start(t);
    predicted.start(t);
    s4net::DriverPeer peer(1-t.slot);
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(true);
    std::vector<uint8_t> packet, reply;
    auto deliver = [&] { CHECK(rx.on_message(packet.data(),packet.size(),100,reply)); };
    int confirmed = 0;
    auto tick = [&] {
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[](int){},[&](int n) {
            CHECK(n == ++confirmed && predicted.trace[n] == straight.trace[n]);
            ++published;
        }));
    };
    std::array<host::pad_wire::Bytes,last+1> remote{};
    for (int n=1; n<=last; ++n) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        auto& p = pads.player[t.slot];
        if (t.route == Route::Ledge && n == 2) p.left_y = -1;
        else if (t.route == Route::Ledge && n == 3) { p.buttons = os::PAD_X; p.left_x = float(t.side); }
        else if (t.route == Route::Slide) {
            if (n == 2) p.left_x = .8f*t.side;
        } else if (n == (t.route == Route::Ledge ? 4 : 2)) {
            p.buttons = os::PAD_L; p.left_x = .6f*t.side; p.left_y = -.8f;
        }
        for (int i : {0,1}) {
            host::pad_wire::Bytes bytes;
            CHECK(host::pad_wire::pack(pads.player[i],bytes));
            CHECK(host::pad_wire::unpack(bytes,pads.player[i]));
            if (i == t.slot) remote[n] = bytes;
            else CHECK(rx.commit(n,bytes.data()));
        }
        straight.step(pads);
        if (n == 1) {
            CHECK(tx.commit(n,remote[n].data()));
            tx.build_commit(1,packet);
            deliver();
        }
        tick();
        CHECK(confirmed == 1);
    }
    CHECK(predicted.trace != straight.trace);
    // Two conflicting hints targeting the same earliest unconfirmed
    // frame. Neither may release output. The commit disagrees with both.
    for (int sign : {1,-1}) {
        os::Pad hint{t.slot ? os::PadKind::Pro : os::PadKind::GameCube};
        hint.left_x = float(sign);
        if (t.route != Route::Slide) hint.buttons = os::PAD_R;
        host::pad_wire::Bytes bytes;
        CHECK(host::pad_wire::pack(hint,bytes));
        tx.build_sample(2,bytes.data(),packet);
        const auto stale = predicted.adapter.picture();
        deliver();
        tick();
        RuntimeAdapter::Tints tints;
        CHECK(confirmed == 1 && !predicted.adapter.tints(stale,tints));
    }
    for (int n=2; n<=last; ++n) CHECK(tx.commit(n,remote[n].data()));
    tx.build_commit(200,packet);
    deliver();
    tick();
    deliver();
    tick();
    CHECK(confirmed == last && peer.counts().rewinds == 3);
    CHECK(peer.counts().replayed == 3*s4net::horizon && predicted.trace == straight.trace);
    rewinds += peer.counts().rewinds;
    const auto& a = predicted.trace;
    if (t.route == Route::Slide) {
        CHECK(a[2].launch && a[2].launch->x*t.side == .6f && !a[2].supported);
        CHECK(a[2].shift.x*t.side > 1.5f);
        for (int n=2; n<=last; ++n) CHECK(a[n].stun == 10-n && a[n].landing == DodgeLanding::None);
    } else if (t.route == Route::Ledge) {
        CHECK(a[2].dropped && a[3].jumped && a[4].dodge && a[5].supported);
        CHECK(a[5].landing == DodgeLanding::Waveland && a[5].lag == 10);
        CHECK(a[5].cooldown == 27 && a[5].speed == a[4].dodge->x);
        CHECK(std::abs(a[5].x*t.side + 8.) < 1e-5 && a[5].y == 0.);
    } else {
        CHECK(a[2].dodge);
        if (t.route == Route::Floor) {
            CHECK(a[3].supported && a[3].landing == DodgeLanding::Wavedash);
            CHECK(a[3].speed == a[2].dodge->x && a[3].lag == 10 && !a[3].dodge);
            const double expected = 9.25 + .5*1.8/(2.4+t.slope*t.side*1.8);
            CHECK(std::abs(a[3].x*t.side - expected) < 1e-5);
            CHECK(a[3].y == t.slope*a[3].x);
        } else {
            CHECK(!a[3].supported && a[3].landing == DodgeLanding::None);
            CHECK(a[3].dodge.has_value() == (t.route == Route::EdgeMiss));
        }
    }
}
}

int main() {
    for (int slot : {0,1}) for (int side : {-1,1}) {
        for (bool platform : {false,true}) for (double slope : {-.25,0.,.25})
            for (auto route : {Route::Floor,Route::EdgeMiss,Route::Interrupt})
                compare({route,slot,side,slope,platform});
        compare({Route::Slide,slot,side,0.,false});
        compare({Route::Ledge,slot,side,0.,false});
    }
    std::printf("Host support fixture: %d cases, %d depth-seven rewinds, %d confirmations\n", cases,rewinds,published);
}
