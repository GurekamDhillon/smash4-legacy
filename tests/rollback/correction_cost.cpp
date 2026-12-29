// SPDX-License-Identifier: GPL-3.0-or-later
// A driver workload matching the checkpoint and digest order in DriverPeer.
// Diagnostics only. No networking, presentation, sound device, or approval.
#include "../../runtime/driver/script.h"
#include "../../runtime/state/save.h"
#include "../../runtime/sched/scheduler.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#ifdef S4_PROFILE_SLICES
#include "../../runtime/sched/slice_profile.h"
#include <map>
#include <vector>
#endif

namespace {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
constexpr size_t depth = 7, count = depth + 1;
static_assert(driver::MOST_CAPTURES >= count && driver::PLAYERS == 2);
uint64_t duration(Time start, Time end) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
}
[[noreturn]] void stop(const char* why) {
    std::fprintf(stderr, "FAIL frame=%llu field=%s\n", (unsigned long long)driver::frame(), why);
    std::exit(1);
}
#ifdef S4_PROFILE_SLICES
// Optional per-step columns reuse the original outer fiber timer. The key
// records the return site after yield, not a function self-time sample.
struct Tally { uint64_t ns = 0, calls = 0; };
struct Bucket : Tally { std::array<Tally,depth> phases{}; };
bool slice_steps = false;
size_t phase = 0;
using Key = std::array<uint32_t,3>;
std::map<Key, Bucket> buckets;
template<bool ByStep>
void observe(int index, uint32_t entry, uint32_t lr, uint64_t ns) {
    auto& b = buckets[{uint32_t(index), entry, lr}];
    b.ns += ns;
    ++b.calls;
    if constexpr (ByStep) {
        b.phases[phase].ns += ns;
        ++b.phases[phase].calls;
    }
}
void finish_row(const Bucket& b) {
    if (slice_steps) {
        for (const auto& t : b.phases)
            std::printf(" %llu %llu", (unsigned long long)t.calls, (unsigned long long)t.ns);
    }
    std::putchar('\n');
}
void summary() {
    std::vector<std::pair<Key, Bucket>> sorted(buckets.begin(), buckets.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b){ return a.second.ns > b.second.ns; });
    Bucket total;
    for (const auto& row : sorted) {
        const auto& b = row.second;
        total.ns += b.ns;
        total.calls += b.calls;
        if (slice_steps) for (size_t i = 0; i < depth; ++i) {
            total.phases[i].calls += b.phases[i].calls;
            total.phases[i].ns += b.phases[i].ns;
        }
    }
    std::printf("slices %llu %llu", (unsigned long long)total.calls, (unsigned long long)total.ns);
    finish_row(total);
    // Print the wider breakdown only after the timed window has ended.
    for (size_t i = 0; i < std::min<size_t>(slice_steps ? 512 : 40, sorted.size()); ++i) {
        const auto& [k,b] = sorted[i];
        std::printf("bucket %u %08X %08X %llu %llu", k[0], k[1], k[2],
                    (unsigned long long)b.calls, (unsigned long long)b.ns);
        finish_row(b);
    }
}
#endif

void checked_step(const driver::Pads& pads) {
    if (driver::step(pads) != driver::Step::Done) stop("step");
}
void load(uint64_t f) {
    if (!driver::restore(f) || driver::frame() != f) stop("restore");
}
struct Point {
    driver::Hashes hashes;
    uint32_t swaps;
    uint64_t frame;
    bool operator==(const Point&) const = default;
};
Point read_point() {
    return {driver::hashes(), driver::pictures(), driver::frame()};
}
struct Cost {
    uint64_t restore = 0, capture = 0, hash = 0, steps = 0, saved = 0, loaded = 0, switches = 0;
    uint64_t seven = 0, full = 0;
};
uint64_t thread_cycles() {
#ifdef _WIN32
    ULONG64 value = 0;
    if (QueryThreadCycleTime(GetCurrentThread(), &value)) return value;
#endif
    return 0;
}
// Choose once at the window boundary. Regular timing has no per-step
// counter queries. These records never participate in a release verdict.
template<bool Profile>
void window(const driver::Script& script, unsigned repeats, bool hold) {
    const uint64_t first = driver::frame();
    const auto previous = hold ? script.at(first - 1) : driver::Pads{};
    std::array<driver::Pads,count> pads;
    std::array<Point,count> oracle;
    // The caller already restored any overlap. All remaining starts are
    // later. Preserve the full capture chains inside both branches below.
    driver::capture_window_start();
    for (size_t n = 0; n < count; ++n) {
        pads[n] = script.at(first+n);
        checked_step(pads[n]);
        oracle[n] = read_point();
        const auto& h = oracle[n].hashes;
        std::printf("reference %llu %u %016llX %016llX %016llX %016llX\n",
                    (unsigned long long)(first+n), oracle[n].swaps, (unsigned long long)h.memory,
                    (unsigned long long)h.threads, (unsigned long long)h.drawn, (unsigned long long)h.heard);
    }
    for (unsigned trial = 0; trial <= repeats; ++trial) for (int port = 0; port < 2; ++port) {
        load(first);
        bool changed = false;
        for (size_t n = 0; n < depth; ++n) {
            auto input = pads[n];
            auto& p = input.player[port];
            if (p.kind == os::PadKind::None) stop("missing-pad");
            if (hold) {
                if (previous.player[port].kind != p.kind) stop("changed-device");
                p = previous.player[port];
            } else {
                p.left_x = p.left_x >= 0 ? -1.f : 1.f;
            }
            if (n) driver::capture();
            checked_step(input);
            const auto predicted = read_point();
            changed |= predicted.hashes.memory != oracle[n].hashes.memory ||
                       predicted.hashes.drawn != oracle[n].hashes.drawn;
        }
        std::array<Point,count> actual;
        Cost t;
        std::array<uint64_t,depth> elapsed{}, cycles{};
        uint64_t restore_cycles = 0;
        if constexpr (Profile) restore_cycles = thread_cycles();
        const auto begin = Clock::now();
        load(first);
        const auto loaded = Clock::now();
        if constexpr (Profile) {
            const auto end_cycles = thread_cycles();
            restore_cycles = restore_cycles && end_cycles > restore_cycles ? end_cycles - restore_cycles : 0;
        }
        t.loaded = state::stats.pages_loaded;
        t.restore = duration(begin, loaded);
        const auto switches = sched::state().switches;
        for (size_t n = 0; n < count; ++n) {
            const auto before = Clock::now();
            if (n) driver::capture();
            uint64_t start_cycles = 0;
            if constexpr (Profile) if (n < depth) start_cycles = thread_cycles();
            const auto captured = Clock::now();
#ifdef S4_PROFILE_SLICES
            if (trial && n < depth) {
                phase = n;
                sched::profile::observe = slice_steps ? observe<true> : observe<false>;
            }
#endif
            checked_step(pads[n]);
#ifdef S4_PROFILE_SLICES
            sched::profile::observe = nullptr;
#endif
            const auto stepped = Clock::now();
            if constexpr (Profile) if (n < depth) {
                const auto end_cycles = thread_cycles();
                elapsed[n] = duration(captured, stepped);
                if (start_cycles && end_cycles > start_cycles) cycles[n] = end_cycles - start_cycles;
            }
            actual[n] = read_point();
            const auto hashed = Clock::now();
            if (n < depth) {
                if (n) { t.capture += duration(before,captured); t.saved += state::stats.pages_saved; }
                t.steps += duration(captured,stepped);
                t.hash += duration(stepped,hashed);
            }
            if (n+1 == depth) {
                t.seven = duration(begin,hashed);
                t.switches = sched::state().switches - switches;
            }
            if (n+1 == count) t.full = duration(begin,hashed);
        }
        for (size_t n = 0; n < count; ++n) {
            if (actual[n] != oracle[n]) {
                std::fprintf(stderr,"first differing correction %llu\n",(unsigned long long)(first+n));
                stop("intermediate");
            }
        }
        if (!trial) continue;
        std::printf("cost %llu %d %u %d", (unsigned long long)first, port+1, trial, int(changed));
        for (auto v : {t.restore,t.capture,t.steps,t.hash,t.seven,t.full,t.loaded,t.saved,t.switches})
            std::printf(" %llu", (unsigned long long)v);
        std::putchar('\n');
        if constexpr (Profile) {
            std::printf("steps %llu %d %u", (unsigned long long)first, port+1, trial);
            for (auto v : elapsed) std::printf(" %llu", (unsigned long long)v);
            for (auto v : cycles) std::printf(" %llu", (unsigned long long)v);
            std::printf(" %llu", (unsigned long long)restore_cycles);
            std::putchar('\n');
        }
        std::fflush(stdout);
    }
}
bool number(const char* arg, unsigned& n) {
    const std::string_view v(arg);
    auto result = std::from_chars(v.data(), v.data()+v.size(), n);
    return result.ec == std::errc{} && result.ptr == v.data()+v.size();
}
} // namespace

int main(int argc, char** argv) {
    bool profile = false, hold = false, sweep = false;
    while (argc > 7) {
        const std::string_view arg(argv[argc - 1]);
        if (arg == "--step-profile" && !profile) profile = true;
#ifdef S4_PROFILE_SLICES
        else if (arg == "--slice-steps" && !slice_steps) slice_steps = true;
#endif
        else if (arg == "--hold-last" && !hold) hold = true;
        else if (arg == "--match-sweep" && !sweep) sweep = true;
        else if (arg.starts_with("--")) return 2;
        else break;
        --argc;
    }
#ifdef S4_PROFILE_SLICES
    if (slice_steps && !profile) return 2;
#endif
    unsigned first = 0, windows = 0, stride = 0, repeats = 0;
    if ((argc != 7 && argc != 8 && argc != 9) || !number(argv[3],first) || !number(argv[4],windows) ||
        !number(argv[5],stride) || !number(argv[6],repeats) || stride < count || !windows || !repeats ||
        (hold && !first) || windows > 10000 || repeats > 1000 || windows*repeats > 10000 ||
        (sweep && (hold || windows != 3 || stride < 23)) ||
        first + uint64_t(windows-1)*stride + count > 100000000) {
        std::fputs("correction_cost IMAGE SCRIPT FIRST WINDOWS STRIDE REPEATS [GAME [PARTIAL_ARCHIVES]] [--step-profile] [--hold-last | --match-sweep]\n",stderr);
        return 2;
    }
    driver::Script script;
    std::string why;
    if (!script.read(argv[2],why)) return 2;
    os::Options opts{};
    if (argc >= 8) opts.game = argv[7];
    if (argc == 9) {
        opts.probe_update_only = true;
        opts.partial_archives = argv[8];
    }
    auto header = [&](bool held) {
        if (opts.probe_update_only) std::puts("diagnostic incomplete base title");
        std::printf("correction diagnostic revision=%s mode=%s slices=%d ns%s%s%s\n", S4_REVISION, S4_COST_DIGEST_MODE,
#ifdef S4_PROFILE_SLICES
                1,
#else
                0,
#endif
                    profile ? " steps=7 restore-cycles=1" : "",
#ifdef S4_PROFILE_SLICES
                    slice_steps ? " slice-steps=7 cap=512" : "",
#else
                    "",
#endif
                    held ? " prediction=held" : "");
        std::fflush(stdout);
    };
    auto finish = [] {
#ifdef S4_PROFILE_SLICES
        summary();
        buckets.clear();
#endif
        if (state::stats.digest_fallback) stop("digest-fallback");
        std::puts("complete diagnostic only");
    };
    if (!sweep) header(hold);
    if (!driver::start(argv[1],opts)) return 1;
    if (sweep) {
#ifdef S4_BUILD
        std::printf("match sweep 2 %016llX %016llX build %s\n", (unsigned long long)driver::hashes().memory,
                    (unsigned long long)script.id, S4_BUILD);
#else
        // Older standalone configurations are usable for diagnostics only.
        std::printf("match sweep 1 %016llX %016llX\n", (unsigned long long)driver::hashes().memory,
                    (unsigned long long)script.id);
#endif
    }
    // The last replay captures all eight *corrected* states. Reuse those
    // checkpoints where the input-transition probes overlap. The consumer
    // still compares every point with a separate straight-through trace.
    const std::array<uint64_t,6> offsets{0, 7, 10, 15, stride, 2ULL*stride};
    for (unsigned i = 0; i < (sweep ? offsets.size() : windows); ++i) {
        const uint64_t f = first + (sweep ? offsets[i] : uint64_t(i)*stride);
        const bool held = sweep ? offsets[i] == 10 : hold;
        if (sweep) header(held);
        if (sweep && driver::frame() > f) load(f);
        while (driver::frame() < f) checked_step(script.at(driver::frame()));
        if (driver::frame() != f) stop("range");
        if (profile) window<true>(script,repeats,held);
        else window<false>(script,repeats,held);
        if (sweep) finish();
    }
    if (sweep) std::puts("complete match sweep diagnostic only");
    else finish();
    return 0;
}
