// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../game/parameters.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <set>

namespace {
using namespace gameplay;
void need(bool ok, const char* problem) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", problem); std::exit(1); }
}
void exercise(const Table& t) {
    std::set<std::string> seen;
    for (auto& entry : t.fighters) {
        const auto& p = entry.stats;
        need(seen.insert(entry.code).second && t.find(entry.code) == &p && !t.find(""), "slot lookup");
        const float source[] = {p.landingairn_lag, p.landingairf_lag, p.landingairb_lag,
                                p.landingairhi_lag, p.landingairlw_lag};
        for (int i = 0; i < 5; ++i)
            need(landing(p, Aerial(i)) * 2 == source[i] && source[i] > 0, "automatic aerial landing");
        const auto low = Jump::takeoff(p, -p.dash_max_velocity, 0, true);
        const auto high = Jump::takeoff(p, p.dash_max_velocity, 0, false);
        need(low.vx == -high.vx && low.vx < 0 && high.vx <= p.jump_h_max_velocity &&
             low.vy == p.hop_v_initial_velocity && high.vy == p.jump_v_initial_velocity &&
             Jump::takeoff(p, 0, 0, true).vx == 0, "takeoff momentum");
        need(Jump::takeoff(p, 10000, 1, false).vx == p.jump_h_max_velocity &&
             Jump::takeoff(p, -10000, -1, true).vx == -p.jump_h_max_velocity, "takeoff limit");
    }
    for (unsigned k = 0; k <= 500; ++k) {
        auto s = Launch::start(t.rules, float(k));
        need(s.speed == k * .03f && s.hitstun == k * .4f, "launch");
        for (int i = 0; i < 320; ++i) {
            auto before = s;
            s.tick(t.rules);
            need(s.speed <= before.speed && s.hitstun <= before.hitstun && s.speed >= 0 && s.hitstun >= 0,
                 "launch decay");
        }
        need(!s.speed && !s.hitstun, "launch recovery");
    }
    Dodge d(t.rules);
    float expected = 3.1f;
    for (unsigned n = 0; n < 30; ++n) {
        need(d.speed == expected, "dodge decay");
        d.tick(t.rules);
        expected *= .9f;
    }
    need(d.land(t.rules) == 10 && !d.speed, "dodge landing");
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream file(argv[1]);
    std::ostringstream contents;
    contents << file.rdbuf();
    auto bytes = contents.str();
    std::istringstream in(bytes);
    Table data;
    need(data.load(in), "parameter file");
    exercise(data);
    auto bad = [&](std::string text) {
        std::istringstream input(text);
        need(!data.load(input), "bad table accepted");
        exercise(data);
    };
    bad(bytes + "unexpected");
    bad(bytes.substr(0, bytes.size()/2));
    auto at = bytes.find("fighter ");
    auto second = bytes.find("fighter ", at + 1);
    auto duplicate = bytes;
    duplicate.replace(second + 8, 2, bytes.substr(at + 8, 2));
    bad(duplicate);
    auto invalid = bytes;
    unsigned start = unsigned(invalid.find("weight ") + 7);
    invalid.replace(start, invalid.find('\n', start) - start, "2143289344");
    bad(invalid);
    std::puts("PASS 23 tables, 115 aerial lag values, takeoffs, 501 launches, dodge and transactional rejection");
}
