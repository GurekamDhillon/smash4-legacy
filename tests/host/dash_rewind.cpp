// SPDX-License-Identifier: GPL-3.0-or-later
// The packet path, adapter and restore are production. The fighter clock,
// action windows, flat floor and one-step integration are a scripted fixture.
#include "../../game/runtime_adapter.h"
#include "../../net/driver_peer.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>

namespace {
using namespace gameplay;
using namespace ground;
constexpr int frames = 1 + s4net::horizon;
static_assert(frames == 8);
RuntimeAdapter predicted;
int runs, checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr,"run %d line %d: %s\n",runs,__LINE__,#x); std::exit(1); } } while (0)
}

namespace driver {
uint64_t frame() { return predicted.frame(); }
void capture() {}
bool restore(uint64_t n) { return predicted.restore(n); }
Step step(const Pads&) { return Step::Done; }
}

namespace {
Parameters fixture() {
    Parameters p{};
    p.walk_max_vel = 1;
    p.walk_accel_mul = .25f;
    p.ground_friction = .5f;
    p.dash_initial_velocity = .5f;
    p.dash_accel_mul = .375f;
    p.dash_accel_base = .125f;
    p.dash_max_velocity = 2;
    return p;
}

void boundaries(int face) {
    auto p = fixture();
    Snapshot g{Action::Walk,1,3,1,Check::ForwardDash,1};
    auto sample = [&](float stick, float speed = 0) {
        CHECK(valid(p,g));
        return step(p,g,face*speed,face*stick,face);
    };
    CHECK(!sample(std::nextafter(.8f,0.f)).transition);
    CHECK(!sample(-1).transition);
    auto launch = sample(.8f,.25f);
    CHECK(launch.transition == Action::Dash && launch.entry_impulse == face*.25f);
    CHECK(!launch.acceleration && !launch.walk_x0);
    CHECK(sample(1,-.25f).entry_impulse == face*.5f);
    CHECK(sample(1,1).entry_impulse == -face*.5f);
    CHECK(sample(1,.5f).acceleration == face*.5f);
    g.traction = .5f;
    CHECK(sample(1).entry_impulse == face*.25f);
    g.tilt_age = 2;
    CHECK(!sample(1).transition && sample(1).walk_x0);
    g = {Action::Dash,1,3,1,Check::Run};
    CHECK(!sample(-1).transition);
    CHECK(!sample(std::nextafter(.625f,0.f)).transition);
    CHECK(sample(.625f).transition == Action::Run);
    g.check = Check::None;
    CHECK(!sample(1).transition && sample(1,1.75f).acceleration == face*.25f);
    CHECK(sample(1,4).acceleration == -face);
    g = {Action::Run,1,3,1,Check::Brake};
    CHECK(!sample(-.625f).transition && !sample(.625f).transition);
    CHECK(sample(std::nextafter(.625f,0.f)).transition == Action::RunBrake);
    CHECK(sample(0,2).acceleration == -face*.5f);
    g.check = Check::None;
    CHECK(!sample(0).transition && sample(0).run_x4 == 0);
    CHECK(sample(1,1).acceleration == face*.1f);
    g = {Action::RunBrake,.5f,3,1};
    CHECK(sample(1,.25f).acceleration == -face*.125f);
    g.check = Check::Run;
    CHECK(!valid(p,g));
    g = {Action::Run,1,3,1};
    p.dash_accel_mul = std::numeric_limits<float>::quiet_NaN();
    CHECK(!valid(p,g));
}

struct State {
    Action action = Action::Wait;
    float speed = 0;
    Motion effect{};
    bool operator==(const State&) const = default;
};
using History = std::array<State,frames+1>;

void interrupts() {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    for (auto& player : cfg.players) {
        player.stats = fixture();
        player.flick = .7f;
        player.jump_buttons = os::PAD_X;
    }
    mu_net::SessionDescriptor desc{};
    desc.profile = Profile::Legacy;
    CHECK(predicted.start(desc,cfg));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    pads.player[0].left_x = 1;
    Events events{};
    auto& e = events[0];
    e.present = true;
    e.ground_motion = {Action::Wait,1,3,1};
    Effects fx{};
    auto tick = [&] {
        CHECK(predicted.tick(predicted.frame(),pads,events,fx));
        return fx[0].ground_motion;
    };
    auto idle = tick();
    CHECK(idle && !idle->transition);
    e.ground_motion = {Action::Wait,1,3,1,Check::ForwardDash,0};
    e.hitlag = true;
    CHECK(!tick());
    e.hitlag = false;
    e.dash.conflicting_action = true;
    CHECK(!tick());
    e.dash.conflicting_action = false;
    e.can_jump = true;
    pads.player[0].buttons = os::PAD_X;
    CHECK(!tick());
    pads.player[0].buttons = 0;
    auto entered = tick();
    CHECK(entered && entered->transition == Action::Dash);
    desc.profile = Profile::Vanilla;
    CHECK(predicted.start(desc) && !tick());
}

void rewind(const Parameters& p, int slot, int face, bool synthetic, bool release) {
    ++runs;
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    for (auto& player : cfg.players) {
        player.stats = p;
        player.flick = .7f;
    }
    mu_net::SessionDescriptor desc{};
    desc.profile = Profile::Legacy;
    RuntimeAdapter linear;
    CHECK(linear.start(desc,cfg) && predicted.start(desc,cfg));
    History expected{}, actual{};
    auto simulate = [&](RuntimeAdapter& adapter, History& h, int n, const driver::Pads& pads) {
        // Index the restored frame's prior state. No speculative speed or
        // action may survive the correction from the old future.
        const auto& prev = h[n-1];
        Snapshot g{prev.action,1,3,1};
        if (prev.action == Action::Wait && n == 2) {
            g.check = Check::ForwardDash;
            g.tilt_age = 0;
        }
        if (prev.action == Action::Dash && n >= 4) g.check = Check::Run;
        if (prev.action == Action::Run && n >= 6) g.check = Check::Brake;
        Events events{};
        auto& e = events[slot];
        e.present = true;
        e.facing = face;
        e.ground_motion = g;
        e.speed = prev.speed;
        Effects effects{};
        CHECK(adapter.tick(n-1,pads,events,effects));
        CHECK(effects[slot].ground_motion && !effects[1-slot].ground_motion);
        const auto& m = *effects[slot].ground_motion;
        h[n] = {m.transition.value_or(prev.action),prev.speed + m.entry_impulse + m.acceleration,m};
    };
    mu_net::InputTransport tx, rx;
    s4net::DriverPeer peer(1-slot);
    int published = 0;
    auto begin = [&](int n, const driver::Pads& pads) { simulate(predicted,actual,n,pads); };
    auto confirm = [&](int n) { CHECK(++published == n && actual[n] == expected[n]); };
    auto tick = [&] { CHECK(peer.tick(rx,begin,[](int){},confirm)); };
    std::vector<uint8_t> packet, reply;
    auto deliver = [&] { CHECK(rx.on_message(packet.data(),packet.size(),100,reply)); };
    for (int n=1; n<=frames; ++n) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        // A held frame-one stick predicts a dash that never took place.
        // A neutral first frame misses the whole dash/run/brake sequence.
        if (release ? n == 1 : (n >= 2 && n <= 5)) pads.player[slot].left_x = float(face);
        for (int i : {0,1}) {
            host::pad_wire::Bytes wire;
            CHECK(host::pad_wire::pack(pads.player[i],wire));
            CHECK(host::pad_wire::unpack(wire,pads.player[i]));
            CHECK((i == slot ? tx : rx).commit(n,wire.data()));
        }
        simulate(linear,expected,n,pads);
        if (n == 1) { tx.build_commit(1,packet); deliver(); }
        tick();
        CHECK(published == 1);
        const auto& idle = release ? expected[n] : actual[n];
        CHECK(idle.action == Action::Wait && idle.speed == 0);
    }
    const auto& active = release ? actual : expected;
    CHECK(active[2].effect.transition == Action::Dash && active[2].speed == face*p.dash_initial_velocity);
    CHECK(active[3].action == Action::Dash && !active[3].effect.transition);
    CHECK(active[4].effect.transition == Action::Run && active[4].effect.run_x4 == face*p.dash_max_velocity*1.3f);
    CHECK(active[5].action == Action::Run);
    if (release) {
        CHECK(active[8].action == Action::Run);
    } else {
        CHECK(active[6].effect.transition == Action::RunBrake);
        CHECK(active[8].action == Action::RunBrake && !active[8].effect.transition);
    }
    if (synthetic && !release) {
        constexpr float speeds[] = {0,0,.5f,1,1.1f,1.19f,.69f,.19f,0};
        for (int i=1; i<=frames; ++i) CHECK(std::abs(expected[i].speed-face*speeds[i]) < 1.e-6f);
    }
    tx.build_commit(200,packet);
    deliver();
    tick();
    CHECK(published == frames && peer.counts().rewinds == 1 && peer.counts().replayed == 7);
    CHECK(actual == expected);
    deliver();
    tick();
    CHECK(published == frames && peer.counts().rewinds == 1 && actual == expected);
}
}

int main(int argc, char** argv) {
    CHECK(argc == 1 || argc == 2);
    interrupts();
    Table table;
    if (argc == 2) {
        std::ifstream input(argv[1]);
        CHECK(table.load(input));
    }
    for (int face : {-1,1}) {
        boundaries(face);
        for (int slot : {0,1}) for (bool release : {false,true}) {
            rewind(fixture(),slot,face,true,release);
            if (argc == 2) for (const auto& f : table.fighters) rewind(f.stats,slot,face,false,release);
        }
    }
    std::printf("PASS %d seven-frame dash rewinds, %d checks, gameplay_accepted=0\n",runs,checks);
}
