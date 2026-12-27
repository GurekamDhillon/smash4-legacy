// SPDX-License-Identifier: GPL-3.0-or-later
// Branch one scripted guest from a single capture. A controller report can
// change RAM alone. Even different draw commands cannot identify a fighter.
#include "../../runtime/driver/script.h"
#include <array>
#include <charconv>
#include <cstdio>
#include <string_view>

namespace {
constexpr unsigned ticks = 60, held = 18;
constexpr const char* names[] = {"neutral", "p1", "p2", "both"};
static_assert(driver::PLAYERS == 2);

struct Plan {
    unsigned start = 3000;
    bool attack = false;
    os::Options options{};
};

bool parse(int argc, char** argv, Plan& plan) {
    if (argc < 3) return false;
    int i = 3;
    while (i < argc && !std::string_view(argv[i]).starts_with("--")) ++i;
    if (i > 5) return false;
    if (i >= 4) plan.options.game = argv[3];
    if (i == 5) {
        plan.options.probe_update_only = true;
        plan.options.partial_archives = argv[4];
    }
    bool start_given = false, input_given = false;
    for (; i < argc; i += 2) {
        if (i + 1 == argc) return false;
        const std::string_view key(argv[i]), value(argv[i + 1]);
        if (key == "--start" && !start_given) {
            start_given = true;
            const auto end = value.data() + value.size();
            const auto r = std::from_chars(value.data(), end, plan.start);
            if (r.ec != std::errc{} || r.ptr != end) return false;
        } else if (key == "--input" && !input_given) {
            input_given = true;
            if (value != "a" && value != "stick") return false;
            plan.attack = value == "a";
        } else return false;
    }
    return plan.start > 0 && plan.start <= 100000000 - ticks;
}

struct Row {
    driver::Hashes hashes;
    uint32_t swaps;
};
using Trace = std::array<Row, ticks>;
Row sample() { return {driver::hashes(), driver::pictures()}; }

const char* mismatch(const Row& a, const Row& b) {
    if (a.hashes.memory != b.hashes.memory) return "memory";
    if (a.hashes.threads != b.hashes.threads) return "threads";
    if (a.hashes.drawn != b.hashes.drawn) return "drawn";
    if (a.hashes.heard != b.hashes.heard) return "heard";
    if (a.swaps != b.swaps) return "swaps";
    return nullptr;
}

bool advance(unsigned frame, const driver::Pads& pads, const char* phase) {
    if (driver::step(pads) == driver::Step::Done && driver::frame() == frame + 1) return true;
    std::fprintf(stderr, "FAIL phase=%s frame=%u field=step\n", phase, frame);
    return false;
}

// Never print guest hashes or file paths. First differences use absolute
// zero-based guest frame numbers. -1 means identical for the entire window.
bool compare(const Trace& a, const Trace& b, unsigned start, const char* label) {
    std::printf("compare=%s", label);
    auto differences = [&](const char* field, auto get) {
        int first = -1;
        unsigned count = 0;
        for (unsigned i = 0; i < ticks; ++i) {
            if (get(a[i]) == get(b[i])) continue;
            if (!count++) first = int(start + i);
        }
        std::printf(" %s_first=%d %s_count=%u", field, first, field, count);
        return count;
    };
    differences("memory", [](const Row& r) { return r.hashes.memory; });
    differences("threads", [](const Row& r) { return r.hashes.threads; });
    const auto drawn = differences("drawn", [](const Row& r) { return r.hashes.drawn; });
    const auto heard = differences("heard", [](const Row& r) { return r.hashes.heard; });
    differences("swaps", [](const Row& r) { return r.swaps; });
    std::putchar('\n');
    return drawn || heard;
}

int run(const Plan& plan, const driver::Script& script) {
    // Ignore all scripted changes from start onward, including any shared
    // attacks. Keep the two controllers already connected during the prefix.
    const auto prefix = script.at(plan.start - 1);
    driver::Pads neutral{};
    for (int p = 0; p < driver::PLAYERS; ++p) {
        if (prefix.player[p].kind == os::PadKind::None) {
            std::fprintf(stderr, "FAIL phase=prefix field=p%d-disconnected\n", p + 1);
            return 1;
        }
        neutral.player[p].kind = prefix.player[p].kind;
    }
    for (unsigned f = 0; f < plan.start; ++f)
        if (!advance(f, script.at(f), "prefix")) return 1;

    const Row origin = sample();
    driver::capture();
    std::array<Trace, 4> traces{};
    // The initial neutral run is linear. Every other run starts after a
    // verified restore. Vary the preceding condition on the second pass.
    constexpr unsigned order[2][4] = {{0, 1, 2, 3}, {0, 2, 1, 3}};
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (const unsigned mask : order[pass]) {
            auto pressed = neutral;
            for (int p = 0; p < driver::PLAYERS; ++p) {
                if (!(mask & (1u << p))) continue;
                if (plan.attack) pressed.player[p].buttons = os::PAD_A;
                else pressed.player[p].left_x = p ? -1.f : 1.f;
            }
            for (unsigned i = 0; i < ticks; ++i) {
                if (!advance(plan.start + i, i < held ? pressed : neutral, names[mask])) return 1;
                const Row row = sample();
                if (!pass) traces[mask][i] = row;
                else if (const auto why = mismatch(traces[mask][i], row)) {
                    std::fprintf(stderr, "FAIL phase=repeat condition=%s frame=%u field=%s\n",
                                 names[mask], plan.start + i, why);
                    return 1;
                }
            }
            if (!driver::restore(plan.start) || driver::frame() != plan.start) {
                std::fprintf(stderr, "FAIL phase=restore condition=%s field=frame\n", names[mask]);
                return 1;
            }
            if (const auto why = mismatch(origin, sample())) {
                std::fprintf(stderr, "FAIL phase=restore condition=%s field=%s\n", names[mask], why);
                return 1;
            }
            std::printf("pass=%u condition=%s frames=%u restored=1\n", pass + 1, names[mask], ticks);
            std::fflush(stdout);
        }
    }
    const bool p1 = compare(traces[1], traces[0], plan.start, "p1-neutral");
    const bool p2 = compare(traces[2], traces[0], plan.start, "p2-neutral");
    const bool distinct = compare(traces[1], traces[2], plan.start, "p1-p2");
    compare(traces[3], traces[0], plan.start, "both-neutral");
    compare(traces[3], traces[1], plan.start, "both-p1");
    compare(traces[3], traces[2], plan.start, "both-p2");
    std::printf("repeated_rows=%u differences=0 restores=8 p1_output=%d p2_output=%d distinct_outputs=%d gameplay_accepted=0\n",
                4 * ticks, int(p1), int(p2), int(distinct));
    return p1 && p2 && distinct ? 0 : 3;
}
} // namespace

int main(int argc, char** argv) {
    Plan plan;
    if (!parse(argc, argv, plan)) {
        std::fputs("pad_responses IMAGE SCRIPT [GAME [PARTIAL_ARCHIVES]] [--start F] [--input stick|a]\n", stderr);
        return 2;
    }
    if (plan.options.probe_update_only) std::puts("diagnostic incomplete base title");
    std::puts("Diagnostic only. Guest output differences do not establish fighter reactions or match completion.");
    std::printf("start=%u frames=%u hold=%u input=%s\n", plan.start, ticks, held,
                plan.attack ? "a" : "p1-right-p2-left");
    std::fflush(stdout);
    driver::Script script;
    std::string error;
    if (!script.read(argv[2], error)) {
        std::fputs("Invalid input script\n", stderr);
        return 2;
    }
    if (!driver::start(argv[1], plan.options)) return 1;
    return run(plan, script);
}
