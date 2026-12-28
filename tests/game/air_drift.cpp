// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -O2 -ffp-contract=off tests/game/air_drift.cpp -o private/drift.exe
#include "../../game/runtime_adapter.h"
#include <iostream>
#include <limits>
#include <sstream>
#include <string_view>
#include <cstdlib>

using namespace gameplay;
using Mode = mu_net::GameplayProfile;

bool invalid_and_stock(const Parameters& p, float limit) {
    return !air_drift(Mode::Vanilla,p,limit,1,-1) &&
           !air_drift(Mode::Legacy,p,0,1,1) &&
           !air_drift(Mode::Legacy,p,limit,0,1.01f) &&
           !air_drift(Mode::Legacy,p,limit,std::numeric_limits<float>::quiet_NaN(),0);
}

bool hold_release_reverse(const Parameters& p, float limit, float speed) {
    for (int frame = 0; frame < 256; ++frame) {
        uint32_t stick, expected_delta, expected_speed;
        if (!(std::cin >> stick >> expected_delta >> expected_speed)) return false;
        const auto delta = air_drift(Mode::Legacy,p,limit,speed,std::bit_cast<float>(stick));
        if (!delta || std::bit_cast<uint32_t>(*delta) != expected_delta) return false;
        speed += *delta;
        if (std::bit_cast<uint32_t>(speed) != expected_speed) return false;
    }
    return true;
}

#define CHECK(x) do { if (!(x)) { std::cerr << "drift failure at line " << __LINE__ << '\n'; std::exit(1); } } while (0)

void seat_and_replay(int port, const Parameters& p, float limit) {
    MatchSetup setup{};
    setup.rules.air_dodge_speed = 3.1f;
    for (auto& player : setup.players) player.flick = .7f;
    setup.players[port].stats = p;
    setup.players[port].jump_buttons = os::PAD_X;
    mu_net::SessionDescriptor d{};
    d.profile = Mode::Legacy;
    RuntimeAdapter adapter;
    CHECK(adapter.start(d,setup));
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Events events{};
    auto& e = events[port];
    e.present = true;
    e.drift_limit = limit;
    Effects fx{};
    CHECK(!adapter.tick(0,pads,events,fx));
    e.fall = {-1.f,0,false};
    e.drift_limit = std::numeric_limits<float>::infinity();
    CHECK(!adapter.tick(0,pads,events,fx) && adapter.frame() == 0);
    e.drift_limit = limit;
    e.dash.grounded = true;
    CHECK(!adapter.tick(0,pads,events,fx) && adapter.frame() == 0);
    e.dash.grounded = false;
    e.dash.dash_attack = true;
    CHECK(!adapter.tick(0,pads,events,fx) && adapter.frame() == 0);
    e.dash.dash_attack = false;
    auto step = [&](float x) {
        pads.player[port].left_x = x;
        CHECK(adapter.tick(adapter.frame(),pads,events,fx));
        CHECK(!fx[1-port].drift_acceleration);
        return fx[port].drift_acceleration;
    };
    e.hitlag = true;
    CHECK(!step(1));
    e.hitlag = false;
    e.dash.conflicting_action = true;
    CHECK(!step(1) && !fx[port].fall);
    e.dash.conflicting_action = false;
    e.can_jump = true;
    pads.player[port].buttons = os::PAD_X;
    CHECK(!step(1) && !fx[port].fall);
    e.can_jump = false;
    e.eligible_press = os::PAD_A;
    pads.player[port].buttons = os::PAD_A;
    CHECK(!step(1) && !fx[port].fall && fx[port].press.buttons == os::PAD_A);
    e.eligible_press = pads.player[port].buttons = 0;
    e.speed = limit*2;
    const auto start = adapter.frame();
    for (int i=0; i<7; ++i) CHECK(step(1).has_value());
    CHECK(adapter.restore(start));
    const auto delta = -(p.air_drift_stick_mul + p.aerial_drift_base);
    for (int i=0; i<7; ++i) CHECK(step(-1) == delta && fx[port].fall);
    CHECK(adapter.restore(start));
    for (int i=0; i<7; ++i) CHECK(step(-1) == delta);
    const auto saved = adapter.picture();
    Controls pushed{};
    pads.player[port].left_x = 1;
    pushed.push(pads,{false,false});
    e.drift_limit = std::numeric_limits<float>::infinity();
    CHECK(!adapter.corrected(int(start+1),pushed,events,fx));
    CHECK(adapter.picture().id == saved.id && adapter.frame() == start+7);
    e.drift_limit = limit;
    e.speed = -limit;
    CHECK(adapter.corrected(int(start+1),pushed,events,fx));
    CHECK(adapter.frame() == start+1 && fx[port].fall && fx[port].drift_acceleration == -delta);
    CHECK(!fx[1-port].drift_acceleration && !fx[1-port].fall);
    e.drift_limit.reset();
    CHECK(!step(1) && fx[port].fall);
    e.drift_limit = limit;
    d.profile = Mode::Vanilla;
    CHECK(adapter.start(d,setup));
    CHECK(!step(-1) && !fx[port].fall);
}

int main(int argc, char** argv) {
    if (argc == 1) {
        Parameters p{};
        p.air_drift_stick_mul = .125f;
        p.aerial_drift_base = .0625f;
        p.aerial_friction = .03125f;
        p.air_drift_max = p.gravity = 1;
        p.terminal_velocity = 2;
        p.fast_fall_velocity = 3;
        CHECK(invalid_and_stock(p,1.5f));
        CHECK(air_drift(Mode::Legacy,p,1.5f,2.f,1.f) == -.5f);
        CHECK(air_drift(Mode::Legacy,p,1.5f,.015625f,0) == -.015625f);
        for (int port : {0,1}) seat_and_replay(port,p,1.5f);
        std::cout << "PASS drift boundaries and seven-tick corrections on both ports\n";
        return 0;
    }
    if (argc!=2 || std::string_view(argv[1])!="--vectors") return 7;
    std::ostringstream raw;
    std::string line;
    while (std::getline(std::cin,line)) {
        raw << line << '\n';
        if (line == "end") break;
    }
    std::istringstream fields(raw.str());
    Table table;
    if (!table.load(fields)) return 1;
    for (const auto& entry : table.fighters) {
        std::string code;
        uint32_t word;
        if (!(std::cin >> code >> word) || code != entry.code) return 2;
        const float limit = std::bit_cast<float>(word);
        if (!invalid_and_stock(entry.stats,limit)) return 3;
        for (int port : {0,1}) seat_and_replay(port,entry.stats,limit);
        for (float sign : {-1.f,1.f}) {
            if (!hold_release_reverse(entry.stats,limit,0.f)) return 4;
            if (!hold_release_reverse(entry.stats,limit,sign*2.f*limit)) return 5;
        }
    }
    if (std::cin >> line || !std::cin.eof() || std::cin.bad()) return 6;
    std::cout << "fighters=" << table.fighters.size() << " ticks=" << table.fighters.size()*4*256
              << " gameplay_accepted=0\n";
}
