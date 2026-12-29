// SPDX-License-Identifier: GPL-3.0-or-later
// Diagnostic for a locally supplied route. Never produces an acceptance trace.
#include "../../runtime/driver/script.h"
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <string_view>

struct Plan {
    unsigned start = 3000, stride = 60, windows = 3, repeat = 1, warmup = 0;
};

static bool window(const driver::Script& script, const Plan& plan) {
    const auto f = driver::frame();
    std::array<driver::Pads, 7> pads;
    for (size_t k = 0; k < pads.size(); ++k) pads[k] = script.at(f+k);
    driver::capture_window_start();
    auto advance = [](const auto& inputs) {
        for (const auto& input : inputs)
            if (driver::step(input) != driver::Step::Done) return false;
        return true;
    };
    if (!advance(pads)) return false;
    const auto reference = driver::hashes();
    const auto swaps = driver::pictures();
    for (unsigned trial = 0; trial < plan.warmup + plan.repeat; ++trial) {
      for (int i = 0; i < 2; ++i) {
        auto predicted = pads;
        for (auto& input : predicted) {
            auto& pad = input.player[i];
            if (pad.kind == os::PadKind::None) return false;
            pad.left_x = pad.left_x >= 0 ? -1.f : 1.f;
        }
        if (!driver::restore(f) || !advance(predicted)) return false;
        const auto different = driver::hashes();
        using Clock = std::chrono::steady_clock;
        using Ms = std::chrono::duration<double,std::milli>;
        const auto start = Clock::now();
        if (!driver::restore(f)) return false;
        const auto loaded = Clock::now();
        if (!advance(pads)) return false;
        const auto finish = Clock::now();
        const double ms = Ms(finish-start).count();
        const bool equal = driver::frame() == f+7 && driver::pictures() == swaps &&
                           driver::hashes() == reference;
        const bool warm = trial < plan.warmup;
        if (warm && equal) continue;
        std::printf("diagnostic frame=%llu p%d draw_changed=%d ram_changed=%d restored=%d replay_ms=%.3f"
                    " restore_ms=%.6f steps_7_ms=%.6f sample=%u at_or_over_12=%d\n",
                    (unsigned long long)f,i+1,different.drawn != reference.drawn,
                    different.memory != reference.memory,equal,ms,Ms(loaded-start).count(),
                    Ms(finish-loaded).count(),warm ? 0u : trial-plan.warmup+1,ms >= 12.);
        std::fflush(stdout);
        if (!equal) return false;
      }
    }
    return true;
}

static bool parse(int argc, char** argv, int& positional, Plan& p) {
    if (argc < 3) return false;
    positional = 3;
    while (positional < argc && !std::string_view(argv[positional]).starts_with("--")) ++positional;
    if (positional > 5) return false;
    for (int i = positional; i < argc; i += 2) {
        if (i+1 >= argc) return false;
        const std::string_view key(argv[i]), value(argv[i+1]);
        unsigned n{};
        const auto end = value.data()+value.size();
        const auto r = std::from_chars(value.data(),end,n);
        if (r.ec != std::errc{} || r.ptr != end) return false;
        if (key == "--start") p.start = n;
        else if (key == "--stride") p.stride = n;
        else if (key == "--windows") p.windows = n;
        else if (key == "--repeat") p.repeat = n;
        else if (key == "--warmup") p.warmup = n;
        else return false;
    }
    return p.stride >= 7 && p.windows && p.windows <= 100000 && p.repeat &&
           p.windows * (uint64_t(p.warmup) + p.repeat) <= 100000 &&
           uint64_t(p.start) + uint64_t(p.windows-1)*p.stride + 7 <= 100000000;
}

int main(int argc, char** argv) {
    Plan plan;
    int positional;
    if (!parse(argc,argv,positional,plan)) {
        std::fputs("input_window IMAGE SCRIPT [GAME [PARTIAL_ARCHIVES]] "
                   "[--start F] [--stride N] [--windows N] [--repeat N] [--warmup N]\n",stderr);
        return 2;
    }
    driver::Script script;
    std::string error;
    if (!script.read(argv[2],error)) return 2;
    os::Options options{};
    if (positional >= 4) options.game = argv[3];
    if (positional == 5) {
        options.probe_update_only = true;
        options.partial_archives = argv[4];
    }
    std::puts("Diagnostic only. No match or timing approval.");
    if (!driver::start(argv[1],options)) return 1;
    for (unsigned i = 0; i < plan.windows; ++i) {
        const auto f = plan.start + i*plan.stride;
        while (driver::frame() < f)
            if (driver::step(script.at(driver::frame())) != driver::Step::Done) return 1;
        if (driver::frame() != f || !window(script,plan)) return 1;
    }
    return 0;
}
