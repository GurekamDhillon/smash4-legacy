// SPDX-License-Identifier: GPL-3.0-or-later
// Compare out-of-order and single-seat reads against sequential playback.
#include "../../runtime/driver/script.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)
using namespace driver;
static bool same(const os::Pad& a, const os::Pad& b) {
    return a.kind == b.kind && a.buttons == b.buttons &&
           a.left_x == b.left_x && a.left_y == b.left_y &&
           a.right_x == b.right_x && a.right_y == b.right_y &&
           a.left_trigger == b.left_trigger && a.right_trigger == b.right_trigger;
}

int main() {
    unsigned queries = 0;
    for (int slot : {-1,0,1}) {
        Script s;
        CHECK(same(s.at(0).player[0],{}) && same(s.player_at(0,1),{}));
        for (unsigned i=0; i<2048; ++i) {
            // Multiple changes on a tick, including explicit disconnects.
            int player = slot<0 ? int((i/2)%2) : slot;
            os::Pad pad{player ? os::PadKind::Pro : os::PadKind::GameCube,
                        i % 63, float(i%65)/64, -.5f, .25f, -1, .5f, 1};
            if (i%11==0) pad = {};
            s.changes.push_back({7 + i/5,player,pad});
        }
        auto check = [&](uint64_t frame) {
            Pads expected{};
            for (const auto& k : s.changes) {
                if (k.frame > frame) break;
                expected.player[k.player] = k.pad;
            }
            const auto actual = s.at(frame);
            for (int i : {0,1}) {
                CHECK(same(actual.player[i],expected.player[i]));
                CHECK(same(s.player_at(frame,i),expected.player[i]));
            }
            ++queries;
        };
        for (uint64_t i=0; i<512; ++i) {
            check(i);
            check(511-i);
            check(i*173 % 512);
        }
        check(std::numeric_limits<uint64_t>::max());
        CHECK(same(s.player_at(400,-1),{}) && same(s.player_at(400,PLAYERS),{}));
    }
    std::printf("PASS %u input lookups, both slots and single-seat scripts\n",queries);
}
