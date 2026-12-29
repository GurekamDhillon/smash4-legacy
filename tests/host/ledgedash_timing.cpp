// SPDX-License-Identifier: GPL-3.0-or-later
// Simulated host only. The fixture supplies the two lips, action callbacks,
// one update per tick and the lag/protection clocks. No title or live timing.
#include "../../game/ledge_pair.h"
#include "../../game/runtime_adapter.h"
#include "../../net/driver_peer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {
using namespace gameplay;
constexpr int end = 51;
static_assert(s4net::horizon == 7);
int trials, confirmations, corrected;
bool csv;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"trial %d line %d: %s\n",trials,__LINE__,#__VA_ARGS__); std::exit(1); } } while(0)

struct Fighter {
    int holder = 0, protection = 0, lag = 0;
    unsigned cooldown = 0;
    bool dropped = false, jumped = false, landed = false, actionable = false, dashed = false;
    bool can_regrab = false;  // Isolated eligibility probe, not a collision.
    float x = 0, y = 0, speed = 0;
    std::optional<influence::Velocity> dodge;
    bool operator==(const Fighter&) const = default;
};
using Row = std::array<Fighter,2>;
struct World {
    ledge::Pair pair{};
    Row players{};
};
struct Run {
    RuntimeAdapter adapter;
    World world{};
    std::array<Row,end+1> trace{};
    int side = 0;
    void start(int facing) {
        side = facing;
        world = {};
        MatchSetup cfg{};
        cfg.rules = {.03f, .4f, .051f, 60, 3, .9f, 10};
        for (auto& p : cfg.players) {
            p.flick = .7f;
            p.neutral = .2f;
            p.jump_buttons = os::PAD_X;
            auto& s = p.stats;
            s.max_jumps = 2;
            s.air_jump_h_multiplier = 1.5f;
            s.jump_v_initial_velocity = 4;
            s.air_jump_v_multiplier = .75f;
            s.ground_friction = .5f;
            s.walk_max_vel = 1;
            s.dash_initial_velocity = 2;
            s.dash_accel_base = .25f;
            s.dash_max_velocity = 3;
        }
        mu_net::SessionDescriptor desc{};
        desc.profile = Profile::Legacy;
        CHECK(adapter.start(desc,cfg));
    }
    void step(const driver::Pads& pads) {
        const int n = int(adapter.frame()) + 1;
        auto& pair = world.pair;
        Events events{};
        for (int i : {0,1}) {
            const int facing = i ? -side : side;
            const auto& pad = pads.player[i];
            auto& f = world.players[i];
            auto& e = events[i];
            e.present = true;
            e.facing = facing;
            ledge::Contact lip{};
            (facing > 0 ? lip.left : lip.right).reachable = true;
            pair.advance_lock(i);
            if (n == 1) {
                CHECK(pair.try_catch(i,lip,true,true,0,0) == facing);
                f.protection = ledge::protect(0);
            } else if (f.protection) --f.protection;
            if (pair.holder(i)) {
                ledge::Input input{};
                input.facing = facing;
                input.main = {pad.left_x,pad.left_y,std::atan2(pad.left_y,std::abs(pad.left_x))};
                const auto request = pair.input(i,input);
                CHECK(request);
                f.dropped = request->action == ledge::Action::Drop;
                pair.animate(i);
            } else if (f.dropped && !f.jumped && (pad.buttons & os::PAD_X)) {
                e.basic_air_jump = {1,FighterEvents::JumpSource::Buttons};
            } else if (f.jumped && !f.landed) {
                if (!f.dodge) {
                    e.dodge = DodgeTick::Begin;
                    e.can_dodge = true;
                    e.origin = DodgeOrigin::Airborne;
                } else {
                    e.dodge = DodgeTick::Hold;
                    if (f.dodge->y < 0 && f.y + f.dodge->y <= 0) {
                        const float contact = f.x - f.y*f.dodge->x/f.dodge->y;
                        if (std::abs(contact) <= 10) {
                            f.x = contact;
                            f.y = 0;
                            e.contact = DodgeContact::LandFloor;
                        }
                    }
                }
            } else if (f.landed) {
                if (f.lag) --f.lag;
                f.actionable = !f.lag;
                if (f.actionable && !f.dashed) {
                    e.speed = f.speed;
                    e.ground_motion = {ground::Action::Wait,1,3,1,ground::Check::ForwardDash,0};
                }
            }
            f.holder = pair.holder(i);
            f.cooldown = pair.cooldown(i);
            auto probe = pair;
            f.can_regrab = probe.try_catch(i,lip,true,true,0,0) == facing;
        }
        Effects fx{};
        CHECK(adapter.tick(n-1,pads,events,fx));
        for (int i : {0,1}) {
            auto& f = world.players[i];
            const auto& effect = fx[i];
            if (effect.air_jump) {
                CHECK(effect.air_jump->used == 2);
                f.jumped = true;
                f.x = -11.f*events[i].facing + effect.air_jump->velocity.vx;
                f.y = -1.f + effect.air_jump->velocity.vy;
            }
            f.dodge = effect.dodge_velocity;
            if (effect.contact.kind != DodgeLanding::None) {
                CHECK(!f.landed && effect.contact.kind == DodgeLanding::Waveland && effect.contact.lag == 10);
                f.landed = true;
                f.lag = int(effect.contact.lag);
                f.speed = effect.contact.ground_speed;
            }
            if (effect.ground_motion) {
                const auto& motion = *effect.ground_motion;
                f.dashed = motion.transition == ground::Action::Dash;
                f.speed += motion.entry_impulse + motion.acceleration;
            }
        }
        trace.at(n) = world.players;
    }
} straight, predicted;
std::array<World,end+1> snapshots;
std::array<int,end+1> visits;
}

namespace driver {
uint64_t frame() { return predicted.adapter.frame(); }
void capture() { snapshots.at(frame()) = predicted.world; }
bool restore(uint64_t n) {
    if (!predicted.adapter.restore(n)) return false;
    predicted.world = snapshots.at(n);
    return true;
}
Step step(const Pads& pads) {
    predicted.step(pads);
    ++visits.at(frame());
    return Step::Done;
}
}

namespace {
// Check the straight run against a separate closed-form fixture timeline.
// The stage position is sampled only for takeoff and first landing.
void expected(const Fighter& f, int n, int since, int face) {
    CHECK(f.holder == (since < 0 ? face : 0));
    CHECK(f.dropped == (since >= 0) && f.jumped == (since >= 1));
    CHECK(f.cooldown == unsigned(since < 0 ? 0 : std::max(0,30-since)));
    CHECK(f.can_regrab == (since >= 30));
    CHECK(f.protection == std::max(0,31-n));
    CHECK(bool(f.dodge) == (since == 2));
    if (f.dodge) CHECK(std::abs(f.dodge->x*face-1.8f) < .00001f && std::abs(f.dodge->y+2.4f) < .00001f);
    if (since == 1) CHECK(f.x*face == -9.5f && f.y == 2);
    CHECK(f.landed == (since >= 3));
    if (since == 3) CHECK(std::abs(f.x*face+8) < .00001f && f.y == 0);
    CHECK(f.lag == (since < 3 ? 0 : std::max(0,13-since)));
    CHECK(f.actionable == (since >= 13) && f.dashed == f.actionable);
    const float speed = since < 3 ? 0.f : since < 13 ? 1.8f : 2.f;
    CHECK(std::abs(f.speed*face-speed) < .00001f);
}

void trial(int remote, int side, int drop, int offset) {
    ++trials;
    visits.fill(0);
    straight.start(side);
    predicted.start(side);
    s4net::DriverPeer peer(1-remote);
    mu_net::InputTransport tx,rx;
    std::vector<uint8_t> packet,reply;
    int shown = 0;
    const int start = drop + offset, ready = drop + 13;
    auto tick = [&] {
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[](int){},[&](int n) {
            CHECK(n == ++shown && predicted.trace[n] == straight.trace[n]);
            ++confirmations;
            const bool replay = (n>=start && n<start+7) || (n>=ready && n<ready+7);
            CHECK(visits[n] == (replay ? 2 : 1));
            corrected += visits[n]-1;
            if (csv) for (int i : {0,1}) {
                const auto& f = predicted.trace[n][i];
                std::printf("%d,%d,%d,%d,%d,%d,%d,%u,%d,%d,%d,%d,%d,%d,%d,%d,%.6f\n",
                    trials,n,i,remote,visits[n],f.holder,f.protection,f.cooldown,f.can_regrab,
                    f.dropped,f.jumped,bool(f.dodge),f.landed,f.lag,f.actionable,f.dashed,f.speed);
            }
        }));
    };
    for (int n=1; n<=end; ++n) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        for (int i : {0,1}) {
            auto& p = pads.player[i];
            const int face = i ? -side : side;
            switch (n-drop-int(i!=remote)) {
            case 0: p.left_y = -1; break;
            case 1: p.buttons = os::PAD_X; p.left_x = float(face); break;
            case 2: p.buttons = os::PAD_L; p.left_x = .6f*face; p.left_y = -.8f; break;
            case 11: case 13: p.left_x = float(face); break; // During lag, then on the first free tick.
            }
            host::pad_wire::Bytes bytes;
            CHECK(host::pad_wire::pack(p,bytes) && host::pad_wire::unpack(bytes,p));
            CHECK((i==remote ? tx : rx).commit(n,bytes.data()));
        }
        straight.step(pads);
        for (int i : {0,1}) expected(straight.trace[n][i],n,n-drop-int(i!=remote),i ? -side : side);
        const int first = n < ready ? start : ready;
        auto deliver = [&] {
            tx.build_commit(n*16000,packet);
            CHECK(rx.on_message(packet.data(),packet.size(),n*16000+1,reply));
            tick();
        };
        if (n>=first && n<first+7) {
            tick();
            CHECK(shown == first-1);
            CHECK(predicted.trace[n][1-remote] == straight.trace[n][1-remote]);
            if (n != first+6) continue;
            CHECK(predicted.trace[first][remote] != straight.trace[first][remote]);
            const auto before = peer.counts();
            deliver();
            CHECK(peer.counts().rewinds == before.rewinds+1 && peer.counts().replayed == before.replayed+7);
            deliver(); // Duplicate packets cannot republish a corrected frame.
            CHECK(peer.counts().rewinds == before.rewinds+1 && peer.counts().replayed == before.replayed+7);
        } else deliver();
        CHECK(shown == n);
    }
    CHECK(shown == end && peer.counts().rewinds == 2 && peer.counts().largest == 7);
}
}

int main(int argc,char** argv) {
    CHECK(argc==1 || (argc==2 && std::string_view(argv[1])=="--csv"));
    csv = argc==2;
    if (csv) std::puts("trial,frame,seat,remote,visits,holder,protection,cooldown,can_regrab,dropped,jumped,dodge,landed,lag,actionable,dashed,speed");
    for (int remote : {0,1}) for (int side : {-1,1}) for (int drop : {17,18,19}) for (int offset : {0,2})
        trial(remote,side,drop,offset);
    std::fprintf(csv ? stderr : stdout, "PASS simulated host ledgedash: %d trials, %d depth-seven rewinds, "
                 "%d corrected frames, %d confirmed frames on both seats, gameplay_accepted=0\n",
                 trials,trials*2,corrected,confirmations);
}
