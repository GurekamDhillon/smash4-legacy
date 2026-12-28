// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/training.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using Load = Training::Loaded;
void check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "FAIL training at %llu: %s\n", (unsigned long long)driver::frame(), message);
    std::exit(1);
}
driver::Pads input(int n) {
    driver::Pads p{};
    p.player[0] = {os::PadKind::GameCube, n % 2 ? os::PAD_A : 0u, n % 2 ? -.8f : .3f};
    p.player[1] = {os::PadKind::Pro, n % 5 ? 0u : os::PAD_B, n % 3 ? .7f : -.6f};
    return p;
}
void buffers() {
    os::Pad tap{os::PadKind::Pro, os::PAD_A, -.75f};
    os::Pad up{os::PadKind::Pro, 0, .25f};
    Press out;
    ButtonBuffer test;
    check(test.frames() == 0 && !test.configure(-1) && !test.configure(11), "buffer bounds/default");
    for (int w = 0; w <= 10; ++w) {
        for (int age = 0; age <= 12; ++age) {
            ButtonBuffer b;
            check(b.configure(w), "buffer setting");
            b.push(tap);
            for (int i = 0; i < age; ++i) b.push(up);
            auto accepted = b.take(os::PAD_A, out);
            check(accepted == (age <= w), "wrong buffer lifetime");
            if (accepted) check(out.age == unsigned(age) && out.at_press.left_x == -.75f &&
                                !b.take(os::PAD_A, out), "lost direction or consumed twice");
        }
    }
    Controls ctrl;
    check(ctrl.buttons[0].configure(10), "per-player window");
    ctrl.push({{tap, tap}});
    ctrl.push({{up, up}});
    check(ctrl.buttons[0].live().left_x == .25f && ctrl.buttons[0].take(os::PAD_A, out) &&
          !ctrl.buttons[1].take(os::PAD_A, out), "per-player isolation or added delay");
    test.configure(10);
    test.push(tap);
    check(test.take(os::PAD_A, out) && out.age == 0, "press delayed");
    for (int i = 0; i < 24; ++i) { test.push(tap); check(!test.take(os::PAD_A, out), "held button repeated"); }
    tap.buttons |= os::PAD_B;
    test.push(up);
    test.push(tap);
    check(test.take(os::PAD_B, out) && test.take(os::PAD_A, out), "unrelated simultaneous presses dropped");
    test.push(up); test.push(tap); test.push({});
    check(!test.take(os::PAD_A, out) && !test.live().buttons, "stale disconnect");
}
void landing_controls() {
    Controls c;
    Parameters p{};
    p.landingairn_lag = 19;
    const os::Pad down{os::PadKind::GameCube, os::PAD_R};
    const os::Pad up{os::PadKind::GameCube};
    check(!c.reset(-1) && !c.reset(driver::PLAYERS), "out-of-range control reset");
    c.buttons[0].configure(8);
    c.l_cancel[0].configure(true);
    c.switches.taunt_cancel = true;
    c.push({{up, up}});
    check(c.l_cancel[0].land(p, Aerial::Neutral) == 19 &&
          c.l_cancel[1].land(p, Aerial::Neutral) == 9 &&
          c.l_cancel[0].flash().r == 1 && c.l_cancel[0].flash().amount > 0 &&
          c.l_cancel[1].flash().amount == 0, "independent manual and automatic modes");
    c.l_cancel[1].configure(true);
    c.push({{down, down}});
    for (int i = 0; i < 7; ++i) c.push({{up, up}}, {true, false});
    check(c.l_cancel[0].land(p, Aerial::Neutral) == 9 &&
          c.l_cancel[1].land(p, Aerial::Neutral) == 19, "hitlag leaked across fighters");
    auto saved = c.l_cancel[1];
    check(c.reset(0) && c.l_cancel[0].flash().amount == 0 && c.l_cancel[0].manual() &&
          c.l_cancel[1] == saved && c.buttons[0].frames() == 8 &&
          c.buttons[0].live().kind == os::PadKind::None, "per-stock preference reset");
    c.push({{down, down}});
    c.push({{up, {}}});
    check(c.l_cancel[1].manual() && c.l_cancel[1].flash().amount == 0 &&
          c.l_cancel[0].land(p, Aerial::Neutral) == 9, "disconnect leaked across fighters");
    c.reset();
    check(c.switches.taunt_cancel && c.l_cancel[0].manual() && c.l_cancel[1].manual() &&
          c.l_cancel[0].flash().amount == 0 && c.buttons[0].frames() == 8, "full control reset");
}
void actions() {
    Switches s;
    bool* options[] = {&s.jump_grab, &s.jump_up_smash, &s.glide_toss, &s.teeter_cancel, &s.taunt_cancel};
    for (int i = 0; i < 5; ++i) {
        *options[i] = true;
        for (int j = 0; j < 5; ++j) check(allow(s, Cancel(j), 1) == (i == j), "coupled cancel switches");
        *options[i] = false;
    }
    for (int i = 0; i < 5; ++i)
        check(allow(s, Cancel::DashAttackUpSmash, i) == (i < 2), "dash attack cancel window");
    for (int facing : {-1, 1}) {
        for (bool bounce : {false, true}) {
            SpecialTurn turn;
            int direction = facing;
            float speed = facing * 2.f;
            turn.start(facing, bounce, true);
            check(turn.finish(true, true, direction, speed) && speed == facing * -2.f &&
                  direction == (bounce ? facing : -facing) && !turn.finish(true, true, direction, speed),
                  "special turn or double reversal");
            turn.start(facing, bounce, false);
            check(!turn.finish(true, true, direction, speed), "excluded special reversed");
            turn.start(facing, bounce, true);
            check(!turn.finish(false, false, direction, speed) && !turn.finish(true, true, direction, speed),
                  "expired reversal window");
        }
    }
    DashTurn dash;
    check(dash.update(true, true, false, false, true) == Turn::ReverseDash &&
          dash.update(false, false, true, false, true) == Turn::PivotSlide, "neutral pivot");
    check(dash.update(true, true, false, false, true) == Turn::ReverseDash &&
          dash.update(false, false, false, true, true) == Turn::ReverseJump, "running reversal into jump");
    check(dash.update(true, true, false, false, true) == Turn::ReverseDash &&
          dash.update(false, false, false, false, false) == Turn::None &&
          dash.update(false, false, true, false, true) == Turn::None, "late pivot");
    check(training_tint(true, true, true) == Tint::Hitstun && training_tint(true, false, true) == Tint::Actionable &&
          training_tint(false, true, true) == Tint::Normal, "training feedback");
}
void fixed_choices(Training& tr) {
    // The host supplies a tech opportunity. Compare each CPU branch to a
    // manually specified controller packet from the same guest checkpoint.
    for (int slot : {0,1}) for (auto choice : {Tech::Miss, Tech::InPlace, Tech::Left, Tech::Right}) {
        tr.state.cpu = choice;
        const auto seed = tr.state.sequence;
        check(tr.save(3), "save fixed drill");
        auto pads = input(5); // both seats holding an unrelated button
        check(tr.practice(pads,slot,true), "fixed tech opportunity");
        const auto branch = driver::hashes();
        auto& selected = pads.player[slot];
        const auto kind = selected.kind;
        selected = {kind};
        if (choice != Tech::Miss) selected.buttons = os::PAD_R;
        if (choice == Tech::Left) selected.left_x = -1;
        if (choice == Tech::Right) selected.left_x = 1;
        for (int i : {0,1}) {
            const auto& actual = tr.state.controls.buttons[i].live();
            const auto& expected = pads.player[i];
            check(actual.kind == expected.kind && actual.buttons == expected.buttons &&
                  actual.left_x == expected.left_x && !actual.left_y && !actual.right_x && !actual.right_y &&
                  !actual.left_trigger && !actual.right_trigger, "wrong tech pad or changed human seat");
        }
        check(tr.practice(input(5),slot,false) && tr.state.sequence == seed, "fixed tech changed RNG");
        const auto after = driver::hashes();
        tr.state.cpu = Tech::Random;
        check(tr.load(3) == Load::Checkpoint && tr.state.cpu == choice, "fixed choice not restored");
        check(tr.step(pads) && driver::hashes() == branch, "wrong simulated tech input");
        check(tr.step(input(5)) && driver::hashes() == after, "tech repeated without opportunity");
    }
}
void slots(const char* image) {
    Training tr;
    check(tr.start(image, {34567}) && tr.load(0) == Load::Missing && !tr.save(4), "slot initialization");
    tr.state.controls.buttons[0].configure(10);
    tr.state.controls.l_cancel[0].configure(true);
    tr.state.cpu = Tech::Random;
    tr.state.sequence = 721;
    Parameters stats{};
    stats.landingairn_lag = 19;
    for (int i = 0; i < 24; ++i) {
        auto pads = input(i);
        if (i == 16) pads.player[0].buttons |= os::PAD_L;
        check(tr.step(pads), "warm-up");
        if (i == 16) check(tr.state.controls.l_cancel[0].land(stats, Aerial::Neutral) == 9, "training landing");
    }
    const auto feedback = tr.state.controls.l_cancel;
    check(feedback[0].flash().amount == .85f * .75f && feedback[1].flash().amount == 0, "training fade");
    check(tr.save(0), "save");
    auto saved = driver::hashes();
    check(tr.step(input(24)) && tr.state.controls.l_cancel != feedback &&
          tr.load(0) == Load::Checkpoint && driver::hashes() == saved &&
          tr.state.controls.l_cancel == feedback, "quick load including timing and flash");
    Press p;
    check(tr.state.controls.buttons[0].take(os::PAD_A, p), "buffer omitted from snapshot");
    auto age = p.age;
    check(tr.load(0) == Load::Checkpoint && tr.state.controls.buttons[0].take(os::PAD_A, p) && p.age == age,
          "consumption leaked into slot");
    auto drill = [&] {
        for (int i = 0; i < 72; ++i) check(tr.practice(input(i), 1, i % 3 == 0), "CPU practice");
    };
    drill();
    const auto branch = driver::hashes();
    auto sequence = tr.state.sequence;
    check(sequence != 721 && tr.save(1), "save long branch");
    check(tr.load(0) == Load::Replayed && driver::hashes() == saved && tr.state.sequence == 721 &&
          tr.state.controls.l_cancel == feedback,
          "expired checkpoint recovery");
    drill();
    check(driver::hashes() == branch && sequence == tr.state.sequence, "CPU choices changed after reload");
    check(tr.load(0) == Load::Replayed, "second long rewind");
    for (int i = 0; i < 72; ++i) check(tr.step(input(1)), "alternative branch");
    check(tr.save(2) && driver::hashes() != branch, "inactive alternative");
    auto alternate = driver::hashes();
    check(tr.load(1) == Load::Replayed && driver::hashes() == branch &&
          tr.load(2) == Load::Replayed && driver::hashes() == alternate, "same-frame slot confusion");
    auto end = input(1);
    end.player[0].buttons = os::PAD_A | os::PAD_PLUS;
    check(!tr.step(end) && tr.load(0) == Load::Replayed && driver::hashes() == saved, "recover after end");
    check(tr.start(image) && tr.load(1) == Load::Missing, "slot leaked to new session");
    fixed_choices(tr);
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    buffers();
    landing_controls();
    actions();
    slots(argv[1]);
    std::puts("PASS: 143 buffer boundaries, per-player L-cancel, restored fades, gesture windows, training branches, CPU replay, restart and 8 fixed tech branches");
}
