// SPDX-License-Identifier: GPL-3.0-or-later
// Link only in the tiny test, never alongside the real engine.
#include "runtime/driver/driver.h"
#include <string_view>
namespace driver {
struct Mock {
    uint64_t frame;
    Hashes hashes;
    uint32_t pictures;
};
static Mock state{},saved{};
static unsigned resets;
static std::string_view mode;
bool start(const char* name,const os::Options& options) {
    mode=name;
    return std::string_view(options.game)=="fixture" && !options.legacy_profile &&
           !options.saves && !options.partial_archives && !options.probe_update_only && mode!="never";
}
uint64_t frame() { return state.frame; }
uint32_t pictures() { return state.pictures; }
Hashes hashes() { return state.hashes; }
void capture_window_start() { saved=state; }
bool restore(uint64_t target) {
    ++resets;
    state=saved;
    if (mode=="badrestore") ++state.hashes.threads;
    return target==state.frame;
}
Step step(const Pads& pads) {
    ++state.frame;
    if (mode=="fault" && state.frame==5) return Step::Stuck;
    if (mode=="sequence" && state.frame==4) {
        constexpr uint32_t expected[]={0,1,2,2,1,0};
        if (resets>=6 || pads.player[0].buttons!=expected[resets]) return Step::Stuck;
    }
    auto& h=state.hashes;
    h.memory+=pads.player[0].buttons;
    h.threads+=pads.player[1].buttons;
    h.drawn=pads.player[0].buttons;
    h.heard=pads.player[1].buttons;
    state.pictures+=1+(h.heard!=0);
    if (mode=="repeat" && resets==2 && state.frame==5) ++h.heard;
    if (mode=="early" && resets==1 && state.frame==4) ++state.pictures;
    return Step::Done;
}
}
