// SPDX-License-Identifier: GPL-3.0-or-later
// Diagnostic for a locally supplied route. Never produces an acceptance trace.
#include "../../runtime/driver/script.h"
#include <array>
#include <chrono>
#include <cstdio>

static bool window(const driver::Script& script) {
    const auto f = driver::frame();
    std::array<driver::Pads, 7> pads;
    for (size_t k = 0; k < pads.size(); ++k) pads[k] = script.at(f+k);
    driver::capture();
    auto advance = [](const auto& inputs) {
        for (const auto& input : inputs)
            if (driver::step(input) != driver::Step::Done) return false;
        return true;
    };
    if (!advance(pads)) return false;
    const auto reference = driver::hashes();
    const auto swaps = driver::pictures();
    for (int i = 0; i < 2; ++i) {
        auto predicted = pads;
        for (auto& input : predicted) {
            auto& pad = input.player[i];
            if (pad.kind == os::PadKind::None) return false;
            pad.left_x = pad.left_x >= 0 ? -1.f : 1.f;
        }
        if (!driver::restore(f) || !advance(predicted)) return false;
        const auto different = driver::hashes();
        const auto start = std::chrono::steady_clock::now();
        if (!driver::restore(f) || !advance(pads)) return false;
        const auto ms = std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start).count();
        const bool equal = driver::frame() == f+7 && driver::pictures() == swaps &&
                           driver::hashes() == reference;
        std::printf("diagnostic frame=%llu p%d draw_changed=%d ram_changed=%d restored=%d replay_ms=%.3f\n",
                    (unsigned long long)f,i+1,different.drawn != reference.drawn,
                    different.memory != reference.memory,equal,ms);
        std::fflush(stdout);
        if (!equal) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3 || argc > 5) {
        std::fputs("input_window IMAGE SCRIPT [GAME [PARTIAL_ARCHIVES]]\n",stderr);
        return 2;
    }
    driver::Script script;
    std::string error;
    if (!script.read(argv[2],error)) return 2;
    os::Options options{};
    if (argc >= 4) options.game = argv[3];
    if (argc == 5) {
        options.probe_update_only = true;
        options.partial_archives = argv[4];
    }
    std::puts("Diagnostic only. No match or timing approval.");
    if (!driver::start(argv[1],options)) return 1;
    for (unsigned f : {3000u,3060u,3120u}) {
        while (driver::frame() < f)
            if (driver::step(script.at(driver::frame())) != driver::Step::Done) return 1;
        if (!window(script)) return 1;
    }
    return 0;
}
