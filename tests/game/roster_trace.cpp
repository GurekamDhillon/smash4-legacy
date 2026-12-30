// SPDX-License-Identifier: GPL-3.0-or-later
// Simulated two-seat host. Scripted landing, takeoff, contact and interrupt
// windows. The adapter owns lag and velocity effects, the peer owns rewinds.
// The native rows supply only aerial lag. Never invent dash stats for them.
#include "../../host/fighter_binding.h"
#include "../../net/driver_peer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gameplay;
using Action = ground::Action;
constexpr int frames = 52, landing_frame = 5;
static_assert(s4net::horizon == 7);
int trials, corrected, confirmed;
bool csv;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"trial %d line %d: %s\n",trials,__LINE__,#__VA_ARGS__); std::exit(1); } } while (0)

struct ProfileRow {
    int id = -1;
    Parameters stats{};
};
Table table;
std::array<ProfileRow,81> profiles;
void load() {
    std::ostringstream encoded;
    std::string line;
    while (std::getline(std::cin,line)) {
        encoded << line << '\n';
        if (line == "end") break;
    }
    std::istringstream stream(encoded.str());
    CHECK(table.load(stream));
    for (int i=0; i<81; ++i) {
        auto& r = profiles[i];
        CHECK(std::cin >> r.id && r.id >= 0 && r.id < 58);
        if (i!=0 && i!=58) CHECK(profiles[i-1].id < r.id);
        auto& p = r.stats;
        if (i < 58) {
            CHECK(std::cin >> p.landingairn_lag >> p.landingairf_lag >> p.landingairb_lag
                  >> p.landingairhi_lag >> p.landingairlw_lag);
        } else {
            std::string code;
            CHECK(std::cin >> code && table.find(code));
            p = *table.find(code);
        }
    }
    CHECK(!(std::cin >> line));
}

struct Route {
    int index, side, face, lag;
    bool manual;
    int begin() const { return landing_frame + lag + 3; }
    bool veteran() const { return index>=58; }
    DodgeOrigin origin() const { return side%2 ? DodgeOrigin::Airborne : DodgeOrigin::JumpTakeoff; }
};
std::array<Route,2> route;
struct State {
    host::FighterKey key{};
    host::pad_wire::Bytes wire{};
    LCancelFlash flash{};
    int lag = 0;
    float vx = 0, vy = 0;
    DodgeLanding contact{};
    Action action = Action::Wait;
    bool operator==(const State&) const = default;
};
using Pair = std::array<State,2>;
using Trace = std::array<Pair,frames+1>;

// A missed event from a still-owned actor must fail. Only explicit absence
// in the restored world permits a gap. Exercise both callback slots.
void reject_bad_callbacks(const host::FighterSeats& seats, const host::FighterOwners& owners,
                          const host::FighterCallbacks& callbacks) {
    for (size_t slot : {0,1}) {
        const auto key = callbacks[slot]->key;
        const size_t seat = owners[0]==key ? 0 : 1;
        CHECK(owners[seat]==key);
        auto bad = callbacks;
        bad[slot]->event.present = false;
        CHECK(!host::bind_fighters(seats,owners,bad));
        bad[slot] = callbacks[1-slot];
        CHECK(!host::bind_fighters(seats,owners,bad));
        bad[slot].reset();
        CHECK(!host::bind_fighters(seats,owners,bad));
        auto changed = owners;
        changed[seat].reset();
        CHECK(!host::bind_fighters(seats,changed,callbacks));
        const auto gap = host::bind_fighters(seats,changed,bad);
        CHECK(gap && !gap->events[seat].present && gap->events[1-seat].present &&
              !gap->seat_for_callback[slot] && gap->seat_for_callback[1-slot]==1-seat);

        // Same entry and kind, new generation. Reject a stale callback in
        // either direction, including after restoring the previous owner.
        changed[seat] = key;
        ++changed[seat]->handle;
        CHECK(!host::bind_fighters(seats,changed,callbacks));
        bad[slot] = callbacks[slot];
        bad[slot]->key = *changed[seat];
        CHECK(host::bind_fighters(seats,changed,bad));
        CHECK(!host::bind_fighters(seats,owners,bad));
        bad[slot]->key = key;
        bad[slot]->key.fighter.kind = (key.fighter.kind+1)%58;
        CHECK(!host::bind_fighters(seats,owners,bad));
        bad[slot]->key = key;
        bad[slot]->key.fighter.entry = seats[1-seat].entry;
        CHECK(!host::bind_fighters(seats,owners,bad));
    }
}

struct Run {
    RuntimeAdapter adapter;
    host::FighterSeats seats{};
    Trace trace{};
    Pair world{};
    void start(const mu_net::SessionDescriptor& desc, const MatchSetup& setup) {
        world = {};
        for (int i : {0,1}) {
            // Scripted, nonconsecutive entries. The kind comes from the
            // native attribute row even for alternate veteran parameters.
            seats[i] = {i ? 2u : 6u, uint32_t(profiles[route[i].index].id)};
            world[i].key = {seats[i], i ? 0x10009u : 0x30007u};
        }
        CHECK(adapter.start(desc,setup));
    }
    void step(const driver::Pads& pads, bool reverse) {
        const int n = int(adapter.frame())+1;
        host::FighterOwners owners{};
        host::FighterCallbacks callbacks{};
        for (int i : {0,1}) {
            auto& s = world[i];
            const auto& r = route[i];
            const int at = n-r.begin();
            CHECK(host::pad_wire::pack(pads.player[i],s.wire));
            if (s.lag) --s.lag;
            owners[i] = s.key;
            auto& e = callbacks[reverse ? 1-i : i].emplace(s.key,FighterEvents{}).event;
            e.present = true;
            e.facing = r.face;
            if (n==landing_frame) e.landing = Aerial(r.side);
            if (!s.lag && at==0) {
                e.dodge = DodgeTick::Begin;
                e.origin = r.origin();
                e.can_dodge = true;
            } else if (at==1) e.dodge = DodgeTick::Decay;
            else if (at==2) {
                e.dodge = DodgeTick::Hold;
                e.contact = DodgeContact::LandFloor;
            } else if (at>=12 && !s.lag && r.veteran()) {
                ground::Snapshot g{s.action,1,10,1};
                if (at==12) {
                    g.check = ground::Check::ForwardDash;
                    g.tilt_age = 0;
                }
                if (at==14 && s.action==Action::Dash) g.check = ground::Check::Run;
                if (at==16 && s.action==Action::Run) g.check = ground::Check::Brake;
                e.speed = s.vx;
                e.ground_motion = g;
            }
        }
        if (n==landing_frame && seats[0].kind==seats[1].kind)
            reject_bad_callbacks(seats,owners,callbacks);
        const auto bound = host::bind_fighters(seats,owners,callbacks);
        CHECK(bound);
        Effects effects{};
        CHECK(adapter.tick(n-1,pads,bound->events,effects));
        const auto ordered = bound->callback_order(effects);
        for (int slot : {0,1}) {
            const auto& fx = ordered[slot];
            // Return to the actor by identity, independent of the binder's
            // own seat lookup. The scalar oracle checks the resulting state.
            auto actor = std::find_if(world.begin(),world.end(),[&](const State& s) {
                return s.key==callbacks[slot]->key;
            });
            CHECK(actor!=world.end() && bound->seat_for_callback[slot]==size_t(actor-world.begin()));
            auto& s = *actor;
            s.flash = fx.flash;
            if (fx.landing_lag) s.lag = int(*fx.landing_lag);
            if (fx.dodge_velocity) {
                s.vx = fx.dodge_velocity->x;
                s.vy = fx.dodge_velocity->y;
            }
            if (fx.contact.kind!=DodgeLanding::None) {
                s.contact = fx.contact.kind;
                s.vx = fx.contact.ground_speed;
                s.vy = 0;
                s.lag = int(fx.contact.lag);
            }
            if (fx.ground_motion) {
                const auto& g = *fx.ground_motion;
                s.action = g.transition.value_or(s.action);
                s.vx += g.entry_impulse + g.acceleration;
            }
        }
        trace.at(n) = world;
    }
} straight, delayed;
Trace snapshots, opposite;
std::array<int,frames+1> visits;
}

namespace driver {
uint64_t frame() { return delayed.adapter.frame(); }
void capture() { snapshots.at(frame()) = delayed.world; }
bool restore(uint64_t n) {
    if (!delayed.adapter.restore(n)) return false;
    delayed.world = snapshots.at(n);
    return true;
}
Step step(const Pads& pads) {
    // The initial network pass visits actors opposite the straight run.
    // Re-enumerate on each replay tick, even inside a single rewind.
    const auto n = frame()+1;
    delayed.step(pads,visits.at(n) ? n%2!=0 : route[0].face>0);
    ++visits.at(frame());
    return Step::Done;
}
}

namespace {
bool near(float a, float b) { return std::abs(a-b)<.00001f; }
void check_frame(int i, int n, const State& s, bool mirrored) {
    const auto& r = route[i];
    const int at = n-r.begin();
    const auto& row = profiles[r.index];
    const int lag = n<landing_frame ? 0 : at<2 ? std::max(0,landing_frame+r.lag-n) : std::max(0,12-at);
    CHECK(s.lag==lag);
    if (r.manual && n>=landing_frame && n<landing_frame+10)
        CHECK(s.flash.amount>0 && s.flash.g>s.flash.r);
    else CHECK(s.flash==LCancelFlash{});
    auto kind = r.origin()==DodgeOrigin::Airborne ? DodgeLanding::Waveland : DodgeLanding::Wavedash;
    CHECK(s.contact==(at<2 ? DodgeLanding::None : kind));
    // Independent unit-vector oracle for the scripted 3:4 diagonal.
    const float magnitude = at<0 ? 0 : at==0 ? 3.1f : 3.1f*.9f;
    CHECK(near(s.vy,at<2 ? -.8f*magnitude : 0.f));
    if (!r.veteran() || at<12) CHECK(near(s.vx,.6f*magnitude*r.face));
    else if (at==12) CHECK(near(s.vx,row.stats.dash_initial_velocity*r.face));
    CHECK(s.action==(!r.veteran() || at<12 ? Action::Wait : at<14 ? Action::Dash :
                     at<16 ? Action::Run : Action::RunBrake));
    host::pad_wire::Values p{};
    CHECK(host::pad_wire::decode(s.wire.data(),p));
    if (mirrored) {
        const auto& old = opposite[n][i];
        host::pad_wire::Values q{};
        CHECK(host::pad_wire::decode(old.wire.data(),q));
        q.axes[0] *= -1;
        CHECK(q==p && s.lag==old.lag && s.flash==old.flash && s.action==old.action &&
              s.contact==old.contact && near(s.vx,-old.vx) && near(s.vy,old.vy));
    }
    if (csv) std::printf("%d,%d,%d,%d,%d,%d,%d,%d,%d,%u,%u,%d,%d,%d,%d,%d,%.9g,%.9g,%.9g\n",
        trials,n,i,row.id,r.veteran(),r.manual,r.face,r.side,visits[n],p.kind,p.buttons,
        p.axes[0],p.axes[1],s.lag,int(s.contact),int(s.action),s.vx,s.vy,s.flash.amount);
}

void trial(int a, int b, int side, int remote, int facing) {
    ++trials;
    visits.fill(0);
    mu_net::SessionDescriptor desc{};
    desc.profile = Profile::Legacy;
    desc.manual_l_cancel = 1u<<remote;
    MatchSetup setup{};
    setup.rules = table.rules;
    for (int i : {0,1}) {
        auto& cfg = setup.players[i];
        const int index = i ? b : a;
        cfg.stats = profiles[index].stats;
        cfg.flick = .7f;
        cfg.neutral = .2f;
        // Index the independent source order, not landing()'s lookup.
        const auto& p = cfg.stats;
        const float full[]{p.landingairn_lag,p.landingairf_lag,p.landingairb_lag,p.landingairhi_lag,p.landingairlw_lag};
        const int direction = (side+i)%5;
        // The first late window must end before takeoff. Leave enough ticks
        // after the second window to observe braking before the trace ends.
        CHECK(full[direction]>=1 && full[direction]<=255);
        route[i] = {index,direction,i ? -facing : facing,int(full[direction]/2),i==remote};
        CHECK(route[i].begin()>=9 && route[i].begin()+16<=frames);
    }
    straight.start(desc,setup);
    delayed.start(desc,setup);
    s4net::DriverPeer peer(1-remote);
    mu_net::InputTransport tx,rx;
    std::vector<uint8_t> packet,reply;
    const int second = route[remote].begin();
    int shown = 0;
    auto tick = [&] {
        CHECK(peer.tick(rx,[](int,const driver::Pads&){},[](int){},[&](int n) {
            CHECK(n==++shown && delayed.trace[n]==straight.trace[n]);
            const bool replay = (n>=2 && n<9) || (n>=second && n<second+7);
            CHECK(visits[n]==(replay ? 2 : 1));
            corrected += visits[n]-1;
            ++confirmed;
            for (int i : {0,1}) check_frame(i,n,delayed.trace[n][i],facing<0);
        }));
    };
    for (int n=1; n<=frames; ++n) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        for (int i : {0,1}) {
            auto& p = pads.player[i];
            const auto& r = route[i];
            const int at = n-r.begin();
            if (r.manual && n==2) p.buttons = os::PAD_L;
            if (!at) {
                p.buttons = os::PAD_R;
                p.left_x = r.face*.6f;
                p.left_y = -.8f;
            }
            if (r.veteran() && at>=12 && at<16) p.left_x = float(r.face);
            host::pad_wire::Bytes bytes;
            CHECK(host::pad_wire::pack(p,bytes) && host::pad_wire::unpack(bytes,p));
            CHECK((i==remote ? tx : rx).commit(n,bytes.data()));
        }
        straight.step(pads,facing<0);
        const int first = n<second ? 2 : second;
        if (n>=first && n<first+7) {
            tick();
            CHECK(shown==first-1 && delayed.trace[n][1-remote]==straight.trace[n][1-remote]);
            if (n!=first+6) continue;
            if (first==2) {
                const auto& miss = delayed.trace[landing_frame][remote];
                CHECK(miss.lag>route[remote].lag && miss.flash.r>miss.flash.g);
            } else CHECK(delayed.trace[first+2][remote].contact==DodgeLanding::None);
        }
        tx.build_commit(n*16000,packet);
        CHECK(rx.on_message(packet.data(),packet.size(),n*16000+1,reply));
        tick();
        CHECK(shown==n);
    }
    CHECK(shown==frames && peer.counts().rewinds==2 && peer.counts().largest==7 &&
          peer.counts().replayed==14);
    if (facing>0) opposite = straight.trace;
}
}

int main(int argc, char** argv) {
    CHECK(argc==1 || (argc==2 && std::string_view(argv[1])=="--csv"));
    csv = argc==2;
    load();
    if (csv) std::puts("trial,frame,seat,attribute_row,veteran,manual_remote,facing,aerial,visits,pad,buttons,lx,ly,lag,last_contact,ground_action,vx,vy,flash");
    // Rotate pairings: each profile gets every aerial and both seats, not a full Cartesian product.
    for (int a=0; a<81; ++a) for (int side=0; side<5; ++side)
        for (int remote : {0,1}) for (int face : {1,-1})
            trial(a,(a+1+side)%81,side,remote,face);
    CHECK(trials==1620 && corrected==14*trials && confirmed==frames*trials);
    // Preserve the existing scalar-oracle CSV schedule. Exercise an extra
    // same-kind match for every playable native row, including kind zero.
    auto* summary = csv ? stderr : stdout;
    const int scheduled = trials;
    csv = false;
    for (int i=0; i<58; ++i) trial(i,i,i%5,i%2,1);
    CHECK(trials==scheduled+58 && corrected==14*trials && confirmed==frames*trials);
    std::fprintf(summary,"PASS simulated host native_lag=58 veteran=23 trials=%d "
                 "depth7=%d replayed=%d confirmed=%d mirrors=%d gameplay_accepted=0\n",
                 trials,2*trials,corrected,confirmed,trials-scheduled);
}
