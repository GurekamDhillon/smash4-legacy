// SPDX-License-Identifier: GPL-3.0-or-later
// Diagnostic companion to rollback_trial. Run via profile_replay.py, which
// checks both independent traces and feeds their agreed prefix on stdin.
#include "../../runtime/driver/script.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
using Clock = std::chrono::steady_clock;
using Tick = Clock::time_point;
constexpr size_t depth = 7;
constexpr char partial_marker[] = "diagnostic incomplete base title";
static_assert(driver::PLAYERS == 2 && driver::MOST_CAPTURES > depth);

[[noreturn]] void stop(uint64_t frame, const char* why) {
    std::fprintf(stderr, "FAIL frame=%llu phase=profile field=%s\n",
                 (unsigned long long)frame, why);
    std::exit(1);
}

uint64_t elapsed(Tick begin, Tick end) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count();
}
uint64_t cycles() {
#ifdef _WIN32
    ULONG64 n = 0;
    if (QueryThreadCycleTime(GetCurrentThread(), &n)) return n;
#endif
    return 0;
}
struct Ref {
    uint32_t pictures;
    driver::Hashes h;
};
struct Sample {
    uint64_t capture, predict, predict_hash;
    std::array<uint64_t, depth + 1> split; // restore, step 1, ... step 7
    uint64_t replay_hash, confirm_restore, confirm_step, confirm_hash, thread_cycles;
    bool changed;
};

void compare(uint64_t f, const Ref& expected, driver::Hashes h) {
    if (driver::draw_hash() != h.drawn) stop(f, "draw-hash");
    if (driver::frame() != f + 1) stop(f, "frame");
    if (driver::pictures() != expected.pictures) stop(f, "pictures");
    if (h.memory != expected.h.memory) stop(f, "memory");
    if (h.threads != expected.h.threads) stop(f, "threads");
    if (h.drawn != expected.h.drawn) stop(f, "drawn");
    if (h.heard != expected.h.heard) stop(f, "heard");
}
void step(uint64_t f, const driver::Pads& pads) {
    if (driver::step(pads) != driver::Step::Done || driver::frame() != f + 1) stop(f, "step");
}
void restore(uint64_t f) {
    if (!driver::restore(f) || driver::frame() != f) stop(f, "restore");
}
driver::Pads wrong(driver::Pads pads, unsigned player) {
    float& x = pads.player[player].left_x;
    x = x >= 0 ? -1.f : 1.f;
    return pads;
}
void probe(uint64_t f, const driver::Pads* inputs, const Ref* ref) {
    for (unsigned p = 0; p != driver::PLAYERS; ++p) {
        bool changed = false;
        for (size_t k = 0; k != depth; ++k) {
            step(f + k, k ? inputs[k] : wrong(inputs[k], p));
            changed |= driver::draw_hash() != ref[k].h.drawn;
        }
        if (!changed) stop(f, "inert-pad");
        restore(f);
    }
}

void replay(uint64_t f, const driver::Pads* inputs, const Ref* ref, Sample& out, bool first) {
    if (driver::frame() != f) stop(f, "position");
    auto start = Clock::now();
    driver::capture_window_start();
    out.capture = elapsed(start, Clock::now());
    if (first) probe(f, inputs, ref);
    const uint32_t before = driver::pictures();
    start = Clock::now();
    for (size_t k = 0; k != depth; ++k) step(f + k, wrong(inputs[k], 1));
    auto after = Clock::now();
    const auto predicted = driver::draw_hash();
    out.predict_hash = elapsed(after, Clock::now());
    out.predict = elapsed(start, after);
    out.changed = predicted != ref[depth - 1].h.drawn;

    // The split timestamps are the only instrumentation inside this interval.
    // Keep the two cycle queries and all endpoint comparisons outside it.
    std::array<Tick, depth + 2> ticks;
    const auto c0 = cycles();
    ticks[0] = Clock::now();
    if (!driver::restore(f)) stop(f, "load");
    ticks[1] = Clock::now();
    for (size_t k = 0; k != depth; ++k) {
        if (driver::step(inputs[k]) != driver::Step::Done) stop(f + k, "replay");
        ticks[k + 2] = Clock::now();
    }
    const auto c1 = cycles();
    out.thread_cycles = c0 && c1 > c0 ? c1 - c0 : 0;
    for (size_t k = 0; k != out.split.size(); ++k)
        out.split[k] = elapsed(ticks[k], ticks[k + 1]);
    start = Clock::now();
    const auto endpoint = driver::hashes();
    out.replay_hash = elapsed(start, Clock::now());
    compare(f + depth - 1, ref[depth - 1], endpoint);

    start = Clock::now();
    restore(f);
    out.confirm_restore = elapsed(start, Clock::now());
    if (driver::pictures() != before) stop(f, "restored-pictures");
    start = Clock::now();
    step(f, inputs[0]);
    after = Clock::now();
    const auto confirmed = driver::hashes();
    out.confirm_hash = elapsed(after, Clock::now());
    out.confirm_step = elapsed(start, after);
    if (driver::pictures() != before + 1) stop(f, "swaps");
    compare(f, ref[0], confirmed);
}
} // namespace

int main(int argc, char** argv) {
    const bool partial = argc == 6 && std::string(argv[4]) == "--probe-base-files";
    if (argc != 3 && argc != 4 && !partial) return 2;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    if (partial) {
        std::string marker;
        if (!std::getline(std::cin, marker) || marker != partial_marker) stop(0, "partial-marker");
        std::ifstream script_file(argv[2]);
        if (!std::getline(script_file, marker) || marker != "# s4 preview probe only") stop(0, "preview-script");
    }
    uint64_t start, count, ticks, script_id, initial;
    if (!(std::cin >> start >> count >> ticks >> std::hex >> script_id >> initial >> std::dec) ||
        count < 1 || count > 100000 || start > 100000000 - count - depth + 1) stop(0, "range");
    if (partial && (start < 3000 || start + count + depth - 1 > 3161)) stop(start, "preview-range");
    std::vector<Ref> ref(count + depth - 1);
    for (size_t i = 0; i != ref.size(); ++i) {
        uint64_t frame;
        auto& r = ref[i];
        if (!(std::cin >> frame >> r.pictures >> std::hex >> r.h.memory >> r.h.threads
                      >> r.h.drawn >> r.h.heard >> std::dec) || frame != start + i ||
            (i && r.pictures != ref[i - 1].pictures + 1)) stop(start + i, "reference");
    }
    std::string text;
    if (std::cin >> text || !std::cin.eof()) stop(start, "tail");
    driver::Script script;
    if (!script.read(argv[2], text) || script.id != script_id) stop(0, "script");
    os::Options opts{};
    opts.start_time = ticks;
    if (argc >= 4) opts.game = argv[3];
    if (partial) {
        opts.probe_update_only = true;
        opts.partial_archives = argv[5];
        std::fputs("Diagnostic only. Incomplete base title. No match or performance approval.\n", stderr);
    }
    if (!driver::start(argv[1], opts) || driver::hashes().memory != initial) stop(0, "boot");
    std::vector<driver::Pads> inputs(ref.size());
    driver::Pads pads{};
    size_t next = 0;
    for (uint64_t f = 0; f != start + ref.size(); ++f) {
        while (next < script.changes.size() && script.changes[next].frame == f) {
            auto& change = script.changes[next++];
            pads.player[change.player] = change.pad;
        }
        if (f < start) { step(f, pads); continue; }
        for (auto& pad : pads.player)
            if (pad.kind == os::PadKind::None) stop(f, "disconnected");
        inputs[f - start] = pads;
    }
    std::vector<Sample> samples(count);
    size_t changed = 0;
    for (size_t i = 0; i != samples.size(); ++i) {
        replay(start + i, inputs.data() + i, ref.data() + i, samples[i], i == 0);
        changed += samples[i].changed;
    }
    if (!changed || driver::frame() != start + count) stop(start, "incomplete-or-inert");
    // No trace data, hash values, or other game state leave the process.
    if (partial) std::cout << partial_marker << '\n';
    std::cout << "s4 replay profile 1\n";
    uint64_t n = start;
    for (const auto& s : samples) {
        std::cout << n++ << ' ' << s.capture << ' ' << s.predict << ' ' << s.predict_hash;
        for (auto ns : s.split) std::cout << ' ' << ns;
        std::cout << ' ' << s.replay_hash << ' ' << s.confirm_restore << ' ' << s.confirm_step
                  << ' ' << s.confirm_hash << ' ' << s.thread_cycles << ' ' << s.changed << '\n';
    }
    std::cout << "complete\n";
    return 0;
}
