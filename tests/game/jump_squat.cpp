// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fighter callbacks. Pass an optional private parameters file.
#include "../../game/runtime_adapter.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace {
using namespace gameplay;
using Source = FighterEvents::JumpSource;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failure at %d\n",__LINE__); std::exit(1); } } while (0)
unsigned launches, corrected, source_checks;

void exercise(const Parameters& p, int port) {
    MatchSetup config{};
    config.rules.air_dodge_speed = 3.1f;
    for (auto& player : config.players) player.flick = .7f;
    config.players[port].stats = p;
    config.players[port].jump_buttons = os::PAD_X | os::PAD_Y;
    mu_net::SessionDescriptor session{};
    session.profile = Profile::Legacy;
    RuntimeAdapter a;
    CHECK(a.start(session,config));
    Events events{};
    auto& e = events[port];
    e.present = true;
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    auto& pad = pads.player[port];
    Effects out{};
    auto tick = [&] {
        CHECK(a.tick(a.frame(),pads,events,out));
        CHECK(!out[1-port].takeoff);
        return out[port].takeoff;
    };
    const int last = int(p.jump_startup_time);
    for (auto source : {Source::Buttons,Source::MainStick,Source::CStick})
        for (int facing : {-1,1}) for (int release=1; release<=last+1; ++release) {
            e.facing = facing;
            e.squat = {source,0,false};
            for (int n=0; n<=last; ++n) {
                e.squat->frame = float(n);
                e.speed = n == last ? facing * p.dash_max_velocity : 0;
                pad.left_x = n == last ? -.125f*facing : 1.f;
                pad.buttons = source != Source::Buttons || n == release ? 0u :
                              uint32_t(n ? os::PAD_Y : os::PAD_X);
                pad.left_y = source == Source::MainStick && n != release ? .3f : .29f;
                pad.right_y = source == Source::CStick && n != release ? .3f : .29f;
                auto launch = tick();
                if (n != last) { CHECK(!launch); continue; }
                CHECK(launch && launch->backward && launch->short_hop == (release < last));
                CHECK(launch->velocity.vy == (release < last ? p.hop_v_initial_velocity : p.jump_v_initial_velocity));
                float vx = e.speed * p.ground_to_air_jump_momentum_multiplier + pad.left_x * p.jump_h_initial_velocity;
                CHECK(launch->velocity.vx == std::clamp(vx,-p.jump_h_max_velocity,p.jump_h_max_velocity));
                ++launches;
            }
        }
    // Correct the final eligible tick, then release only on the takeoff
    // frame. The predicted short hop must not leak into the corrected run.
    pad.left_x = 0;
    pad.buttons = os::PAD_X;
    e.squat = {Source::Buttons,0,false};
    CHECK(!tick());
    const int first = int(a.frame())+1;
    e.squat->frame = float(last-1);
    pad.buttons = 0;
    CHECK(!tick());
    e.squat->frame = float(last);
    auto launch = tick();
    CHECK(launch && launch->short_hop && !launch->backward);
    Controls pushed{};
    pad.buttons = os::PAD_X;
    pushed.buttons[port].push(pad);
    e.squat->frame = -1;
    CHECK(!a.corrected(first,pushed,events,out) && a.frame() == uint64_t(first+1));
    e.squat->frame = float(last-1);
    CHECK(a.corrected(first,pushed,events,out) && !out[port].takeoff);
    pad.buttons = 0;
    pushed.buttons[port].push(pad);
    e.squat->frame = float(last);
    CHECK(a.corrected(first+1,pushed,events,out));
    CHECK(out[port].takeoff && !out[port].takeoff->short_hop);
    ++corrected;

    // Rewind across a different jump. A callback for the discarded jump
    // must not change which control releases the one at the checkpoint.
    for (auto source : {Source::Buttons,Source::MainStick,Source::CStick}) {
        const auto other = source == Source::Buttons ? Source::MainStick : Source::Buttons;
        CHECK(a.start(session,config));
        auto hold = [&](Source input) {
            pad.buttons = input == Source::Buttons ? uint32_t(os::PAD_Y) : 0;
            pad.left_y = input == Source::MainStick ? 1.f : 0.f;
            pad.right_y = input == Source::CStick ? 1.f : 0.f;
        };
        hold(source);
        e.squat = {source,0,false};
        CHECK(!tick());
        Controls start{};
        start.push(pads);
        e.squat->frame = float(last-1);
        e.squat->source = other;
        CHECK(!a.tick(1,pads,events,out) && a.frame()==1 && !out[port].takeoff);
        e.squat->source = source;
        CHECK(!tick());
        e.squat->frame = float(last);
        launch = tick();
        CHECK(launch && !launch->short_hop);
        // A repeated callback cannot apply takeoff velocity twice, even if
        // its source is unchanged. A new frame-zero jump is still legal.
        CHECK(!a.tick(3,pads,events,out) && a.frame()==3 && !out[port].takeoff);
        hold(other);
        e.squat = {other,0,false};
        CHECK(!tick());
        const auto before = a.picture();
        auto stale = start;
        stale.push(pads);
        // The current jump really uses 'other', but the pre-tick checkpoint
        // had already finished a jump. Validate there before rewinding.
        e.squat->frame = float(last);
        CHECK(!a.corrected(4,stale,events,out));
        CHECK(a.frame()==4 && a.picture().id==before.id && a.can_restore(3) && !out[port].takeoff);
        e.squat->frame = float(last-1);
        CHECK(!a.corrected(2,stale,events,out));
        CHECK(a.frame()==4 && a.picture().id==before.id && a.can_restore(3) && !out[port].takeoff);
        for (bool release : {true,false}) {
            auto inputs = start;
            hold(release ? other : source);
            inputs.push(pads);
            e.squat = {source,float(last-1),false};
            CHECK(a.corrected(2,inputs,events,out) && !out[port].takeoff);
            hold(release ? source : other); // too late to change the choice
            inputs.push(pads);
            e.squat->frame = float(last);
            CHECK(a.corrected(3,inputs,events,out));
            const auto& corrected_jump = out[port].takeoff;
            CHECK(corrected_jump && corrected_jump->short_hop==release && !out[1-port].takeoff);
            CHECK(corrected_jump->velocity.vy==(release ? p.hop_v_initial_velocity : p.jump_v_initial_velocity));
        }
        ++source_checks;
    }

    // A non-frozen exit interrupts startup. Correcting the exit to a
    // frozen tick must restore the source and the latched short hop.
    CHECK(a.start(session,config));
    e.squat = {Source::Buttons,0,false};
    pad.buttons = os::PAD_X;
    CHECK(!tick());
    e.squat->frame = 1;
    pad.buttons = 0;
    CHECK(!tick());
    e.squat.reset();
    CHECK(!tick());
    e.squat = {Source::Buttons,float(last),false};
    CHECK(!a.tick(3,pads,events,out) && a.frame()==3 && !out[port].takeoff);
    e.squat = {Source::Buttons,0,true};
    CHECK(!a.tick(3,pads,events,out) && a.frame()==3 && !out[port].takeoff);
    e.squat->animation_done = false;
    CHECK(!tick());
    const auto current = a.picture();
    Controls replay{};
    replay.push(pads);
    e.squat->animation_done = true;
    CHECK(!a.corrected(3,replay,events,out) && !out[port].takeoff);
    e.squat = {Source::Buttons,float(last),false};
    CHECK(!a.corrected(4,replay,events,out) && !out[port].takeoff);
    CHECK(a.frame()==4 && a.picture().id==current.id && a.can_restore(3));
    e.squat.reset();
    e.hitlag = true;
    CHECK(a.corrected(3,replay,events,out) && !out[port].takeoff);
    e.hitlag = false;
    e.squat = {Source::MainStick,float(last),false};
    replay.push(pads);
    CHECK(!a.corrected(4,replay,events,out) && !out[port].takeoff);
    e.squat->source = Source::Buttons;
    CHECK(a.corrected(4,replay,events,out) && out[port].takeoff && out[port].takeoff->short_hop);
    // A hit that starts hitlag is an actual interruption.
    e.squat.reset();
    e.hitlag = true;
    e.damage = DamageTick::Impact;
    CHECK(a.corrected(3,replay,events,out) && !out[port].takeoff);
    e.hitlag = false;
    e.damage = DamageTick::None;
    e.squat = {Source::Buttons,float(last),false};
    replay.push(pads);
    CHECK(!a.corrected(4,replay,events,out) && !out[port].takeoff);

    session.cancel_switches = 1;
    session.action_buffer[port] = 3;
    CHECK(a.start(session,config));
    e.squat = {Source::Buttons,0,false};
    pad.buttons = os::PAD_X;
    CHECK(!tick());
    e.squat->frame = 1;
    pad.buttons = os::PAD_A;
    e.eligible_press = os::PAD_A;
    e.cancel = Cancel::JumpGrab;
    CHECK(!tick() && out[port].press.buttons == os::PAD_A);
    e.squat->frame = float(last);
    CHECK(!a.tick(2,pads,events,out) && a.frame()==2 && !out[port].takeoff);
    e.squat.reset();
    e.cancel.reset();
    e.eligible_press = os::PAD_X;
    CHECK(!tick() && !out[port].press.buttons);
    e.squat = {Source::Buttons,0,false};
    pad.buttons = os::PAD_X;
    CHECK(!tick());
    e.squat->frame = 1;
    pad.buttons = 0;
    e.hitlag = true;
    CHECK(!tick());
    e.hitlag = false;
    e.squat->animation_done = true;
    launch = tick();
    CHECK(launch && !launch->short_hop);
    // A controller replacement resets input edges, not an existing
    // fighter's hop choice. A fresh stock must discard that choice.
    for (bool reset : {false,true}) {
        e.squat = {Source::Buttons,0,false};
        pad.buttons = os::PAD_Y;
        CHECK(!tick());
        e.squat->frame = 1;
        pad.buttons = 0;
        CHECK(!tick());
        pad.kind = pad.kind == os::PadKind::Pro ? os::PadKind::GameCube : os::PadKind::Pro;
        pad.buttons = os::PAD_X;
        e.new_stock = reset;
        e.squat->frame = float(last);
        launch = tick();
        CHECK(launch && launch->short_hop == !reset);
        e.new_stock = false;
    }
    // Idle and controller replacement do not resurrect a finished jump.
    // A stock change or absent slot can seed a mid-squat snapshot again.
    e.squat.reset();
    CHECK(!tick());
    pad.kind = pad.kind == os::PadKind::Pro ? os::PadKind::GameCube : os::PadKind::Pro;
    e.squat = {Source::Buttons,1,true};
    CHECK(!a.tick(a.frame(),pads,events,out) && !out[port].takeoff);
    e.new_stock = true;
    CHECK(tick());
    e.new_stock = false;
    e.present = false;
    CHECK(!tick());
    e.present = true;
    CHECK(tick());
    session = {};
    session.profile = Profile::Vanilla;
    CHECK(a.start(session) && !tick());
}
}

int main(int argc, char** argv) {
    CHECK(argc == 1 || argc == 2);
    if (argc == 2) {
        std::ifstream file(argv[1]);
        Table table{};
        CHECK(table.load(file));
        for (const auto& f : table.fighters)
            for (int port : {0,1}) exercise(f.stats,port);
    } else {
        Parameters p{};
        p.jump_startup_time = 4;
        p.jump_h_max_velocity = 1;
        p.dash_max_velocity = 2;
        p.ground_to_air_jump_momentum_multiplier = .8f;
        p.jump_h_initial_velocity = 1;
        p.jump_v_initial_velocity = 3;
        p.hop_v_initial_velocity = 2;
        for (int port : {0,1}) exercise(p,port);
    }
    std::printf("PASS %u jump squat traces, %u corrections, %u source checks, gameplay_accepted=0\n",
                launches,corrected,source_checks);
}
