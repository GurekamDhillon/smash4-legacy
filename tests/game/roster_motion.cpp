// SPDX-License-Identifier: GPL-3.0-or-later
// Build with -std=c++20 -ffp-contract=off -I runtime/ppc. See roster_motion.py.
#include "../../game/rule_binding.h"
#include <iostream>
#include <sstream>
#include <vector>

using namespace gameplay;
namespace {
struct Sample {
    float speed, stick, vx, full, hop;
};
struct Source {
    std::string code;
    std::array<uint32_t,24> words;
    unsigned jumps;
    std::vector<Sample> samples;
};

bool test(const Parameters& p, const Source& source) {
    const std::array<float,24> fields{
        p.walk_accel_mul,p.walk_accel_base,p.walk_max_vel,p.ground_friction,
        p.dash_initial_velocity,p.dash_accel_mul,p.dash_accel_base,p.dash_max_velocity,
        p.jump_startup_time,p.jump_h_initial_velocity,p.jump_v_initial_velocity,
        p.ground_to_air_jump_momentum_multiplier,p.jump_h_max_velocity,p.hop_v_initial_velocity,
        p.air_jump_v_multiplier,p.air_jump_h_multiplier,p.gravity,p.terminal_velocity,
        p.air_drift_stick_mul,p.aerial_drift_base,p.air_drift_max,p.aerial_friction,
        p.fast_fall_velocity,p.standing_turn_frames};
    for (size_t i = 0; i < fields.size(); ++i)
        if (std::bit_cast<uint32_t>(fields[i]) != source.words[i]) return false;
    if (p.max_jumps != source.jumps) return false;
    for (const auto& s : source.samples)
        for (bool hop : {false,true}) {
            const auto jump = Jump::takeoff(p,s.speed,s.stick,hop);
            if (jump.vx != s.vx || jump.vy != (hop ? s.hop : s.full)) return false;
        }
    return true;
}
}

int main() {
    std::ostringstream buffer;
    std::string line;
    while (std::getline(std::cin,line)) {
        buffer << line << '\n';
        if (line == "end") break;
    }
    Table table{};
    std::istringstream input(buffer.str());
    if (!table.load(input)) return 2;
    std::array<Source,23> source{};
    std::array<VeteranId,23> mapping{};
    for (size_t n = 0; n < source.size(); ++n) {
        auto& row = source[n];
        if (!(std::cin >> row.code)) return 2;
        for (size_t j = 0; j < n; ++j) if (source[j].code == row.code) return 2;
        for (auto& w : row.words) if (!(std::cin >> w)) return 2;
        if (!(std::cin >> row.jumps)) return 2;
        row.samples.resize(9*201);
        for (auto& s : row.samples)
            if (!(std::cin >> s.speed >> s.stick >> s.vx >> s.full >> s.hop)) return 2;
        mapping[22-n] = {uint8_t(251-7*n),row.code};
    }
    char extra;
    if (std::cin >> extra) return 2;
    unsigned ports = 0;
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Legacy;
    for (size_t a = 0; a < source.size(); ++a)
        for (size_t b = 0; b < source.size(); ++b) {
            for (int port : {0,1}) {
                d.players[port].present = true;
                d.players[port].character = uint8_t(251-7*(port ? b : a));
            }
            const auto match = veteran_rules(d,table,mapping,{});
            if (!match || !test(match->players[0].stats,source[a]) ||
                !test(match->players[1].stats,source[b])) return 1;
            ports += 2;
        }
    std::cout << "ports=" << ports << " fields=" << ports*25
              << " takeoffs=" << ports*source[0].samples.size()*2 << " gameplay_accepted=0\n";
}
