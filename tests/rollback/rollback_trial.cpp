// SPDX-License-Identifier: GPL-3.0-or-later
// Consume an independent headless trace. Run through verify.py, which validates
// every reference row and requires two independent processes before this one.
#include "../../runtime/driver/script.h"
#include "../../runtime/state/save.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace {
using driver::Pads;
using driver::Hashes;
using driver::Step;
using Frame = uint64_t;
using Clock = std::chrono::steady_clock;
constexpr unsigned depth = 7;
constexpr unsigned max_trials = 100000;
static_assert(driver::PLAYERS == 2 && driver::MOST_CAPTURES >= depth + 1);

[[noreturn]] void invalid(const char* message) {
    std::fprintf(stderr, "invalid trial: %s\n", message);
    std::exit(2);
}
[[noreturn]] void fail(Frame f, const char* phase, const char* what) {
    std::fprintf(stderr, "FAIL frame=%llu phase=%s field=%s\n",
                 (unsigned long long)f, phase, what);
    std::exit(1);
}
uint64_t number(const std::string& s, int base = 10) {
    uint64_t n;
    const char* end = s.data() + s.size();
    const auto r = std::from_chars(s.data(), end, n, base);
    if (r.ec != std::errc{} || r.ptr != end) invalid("malformed number");
    return n;
}

struct Row {
    uint32_t pictures;
    Hashes h;
};
struct Trace {
    Frame from, count, time, script, initial;
    std::vector<Row> rows;
    explicit Trace(const char* path, bool partial) {
        std::ifstream input(path);
        auto field = [&](const std::string& name) {
            std::string line;
            if (!std::getline(input, line)) invalid("short trace");
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.starts_with(name)) invalid("unexpected trace field");
            return line.substr(name.size());
        };
        if (partial && !field("diagnostic incomplete base title").empty()) invalid("partial title marker");
        if (!field("s4 frame log 1").empty()) invalid("trace version");
        if (field("revision ") != S4_REVISION) invalid("revision mismatch");
        if (field("build ") != S4_BUILD) invalid("build mismatch");
        if (field("platform ").empty()) invalid("missing metadata");
        initial = number(field("start_memory "), 16);
        script = number(field("script "), 16);
        time = number(field("start_time "));
        from = number(field("from "));
        const auto end = number(field("frames "));
        if (partial && (from < 3000 || end > 3161)) invalid("outside preview probe interval");
        if (end > 100000000 || from >= end || end - from < depth ||
            end - from > max_trials + depth - 1) invalid("range");
        count = end - from - depth + 1;
        number(field("system_functions_missing "));
        if (!field("frame pictures memory threads drawn heard").empty()) invalid("trace columns");
        for (Frame f = from; f < end; ++f) {
            std::string row = field("");
            std::array<uint64_t, 6> values{};
            for (unsigned i = 0; i < 6; ++i) {
                auto sep = row.find(' ');
                if ((sep == std::string::npos) != (i == 5)) invalid("trace width");
                auto token = row.substr(0, sep);
                if (i >= 2 && token.size() != 16) invalid("hash width");
                values[i] = number(token, i < 2 ? 10 : 16);
                if (i < 5) row.erase(0, sep + 1);
            }
            if (values[0] != f || values[1] > UINT32_MAX) invalid("trace sequence");
            rows.push_back({(uint32_t)values[1], {values[2], values[3], values[4], values[5]}});
        }
        if (!field("complete").empty() || input.peek() != EOF) invalid("missing or extra trace data");
    }
    const Row& at(Frame f) const { return rows.at((size_t)(f - from)); }
};

void compare(Frame f, const char* phase, const Row& expected) {
    if (driver::frame() != f + 1) fail(f, phase, "frame");
    if (driver::pictures() != expected.pictures) fail(f, phase, "pictures");
    const Hashes actual = driver::hashes();
    if (driver::draw_hash() != actual.drawn) fail(f, phase, "draw-hash");
    if (actual.memory != expected.h.memory) fail(f, phase, "memory");
    if (actual.threads != expected.h.threads) fail(f, phase, "threads");
    if (actual.drawn != expected.h.drawn) fail(f, phase, "drawn");
    if (actual.heard != expected.h.heard) fail(f, phase, "heard");
}
void check_step(Frame f, const char* phase, Step result) {
    if (result != Step::Done) {
        fail(f, phase, result == Step::Ended ? "ended" : result == Step::Stuck ? "stuck" : "not-started");
    }
    if (driver::frame() != f + 1) fail(f, phase, "progress");
}
void rewind_to(Frame f, const char* phase) {
    if (!driver::restore(f) || driver::frame() != f) fail(f, phase, "restore");
}
Pads predict(Pads pads, int player) {
    auto& p = pads.player[player];
    // Force an incorrect left stick, keeping the original device type and buttons.
    p.left_x = p.left_x >= 0 ? -1.f : 1.f;
    return pads;
}

// This is deliberately stricter than comparing the input buffer. The fixture
// changes a draw command when the simulation reads either player's left stick.
// Pick a controllable interval in an external script, not a passive menu.
void input_probe(const Trace& t, const std::vector<Pads>& inputs) {
    const Frame f = t.from;
    driver::capture();
    for (int p = 0; p < 2; ++p) {
        bool changed = false;
        for (unsigned k = 0; k < depth; ++k) {
            Pads test = k == 0 ? predict(inputs[0], p) : inputs[k];
            check_step(f + k, "probe", driver::step(test));
            changed |= driver::draw_hash() != t.at(f + k).h.drawn;
        }
        if (!changed) fail(f, "probe", p ? "player2-no-draw-response" : "player1-no-draw-response");
        rewind_to(f, "probe");
    }
}

void run(const Trace& t, const std::vector<Pads>& inputs) {
    input_probe(t, inputs);
    const char* setting = std::getenv("S4_ROLLBACK_PROGRESS");
    const bool progress = setting && std::string(setting) == "1";
    constexpr size_t batch = 250;
    uint64_t compared = 0, endpoints = 0, guessed = 0, changed = 0;
    std::vector<double> samples;
    samples.reserve(t.count);
    for (size_t i = 0; i < t.count; ++i) {
        const Frame f = t.from + i;
        if (driver::frame() != f) fail(f, "start", "frame");
        if (i) driver::capture_window_start(); // The initial capture survives both probes.
        const uint32_t before = driver::pictures();
        for (unsigned k = 0; k < depth; ++k) {
            check_step(f + k, "predict", driver::step(predict(inputs[i + k], 1)));
            ++guessed;
        }
        if (driver::frame() != f + depth) fail(f, "predict", "depth");
        const auto last = f + depth - 1;
        changed += driver::draw_hash() != t.at(last).h.drawn;

        // Exactly one restore and seven steps. All inputs are precomputed.
        // No captures, trace IO, prediction, state hashing or presentation here.
        std::array<Step, depth> status{};
        const auto start = Clock::now();
        const bool restored = driver::restore(f);
        if (restored)
            for (unsigned k = 0; k < depth; ++k) {
                status[k] = driver::step(inputs[i + k]);
                if (status[k] != Step::Done) break;
            }
        const auto finish = Clock::now();
        if (!restored) fail(f, "replay", "restore");
        for (unsigned k = 0; k < depth; ++k)
            if (status[k] != Step::Done) check_step(f + k, "replay", status[k]);
        compare(last, "replay", t.at(last));
        ++endpoints;
        samples.push_back(std::chrono::duration<double, std::milli>(finish - start).count());

        // Slide exactly one frame. This extra restore is OUTSIDE the timer.
        // Confirm the new authoritative frame, including the last one requested.
        rewind_to(f, "confirm");
        if (driver::pictures() != before) fail(f, "confirm", "restored-picture-count");
        check_step(f, "confirm", driver::step(inputs[i]));
        if (driver::pictures() != before + 1) fail(f, "confirm", "no-single-picture");
        compare(f, "confirm", t.at(f));
        ++compared;
        // Report only confirmed windows. Keep all IO outside the timer and
        // leave the final, machine-checked stdout report unchanged.
        if (progress && (compared % batch == 0 || compared == t.count)) {
            const size_t offset = ((samples.size() - 1) / batch) * batch;
            const auto first = samples.begin() + offset;
            const auto worst = std::max_element(first, samples.end());
            const auto missed = std::count_if(first, samples.end(), [](double ms) { return ms >= 12.; });
            std::fprintf(stderr, "PROGRESS confirmed=%llu total=%llu first=%llu last=%llu "
                         "slowest=%llu max_ms=%.5f at_or_over_12=%zu\n",
                         (unsigned long long)compared, (unsigned long long)t.count,
                         (unsigned long long)(t.from + offset), (unsigned long long)f,
                         (unsigned long long)(t.from + (worst - samples.begin())), *worst, (size_t)missed);
            std::fflush(stderr);
        }
    }
    if (!changed || compared != t.count || endpoints != t.count || guessed != t.count * depth ||
        samples.size() != t.count) fail(t.from, "summary", "incomplete-or-inert");
    // A fallback in this process is not covered by either straight run.
    if (state::stats.digest_fallback) fail(t.from, "summary", "digest-fallback");
    std::sort(samples.begin(), samples.end());
    const auto percentile = [&](unsigned p) { return samples[(samples.size() * p + 99) / 100 - 1]; };
    const auto over = samples.end() - std::lower_bound(samples.begin(), samples.end(), 12.);
    std::printf("confirmed=%llu depth=7 endpoints=%llu predicted=%llu divergent_draws=%llu differences=0\n",
                (unsigned long long)compared, (unsigned long long)endpoints,
                (unsigned long long)guessed, (unsigned long long)changed);
    std::printf("load_plus_seven_ms n=%zu p50=%.5f p95=%.5f p99=%.5f max=%.5f at_or_over_12=%zu\n",
                samples.size(), percentile(50), percentile(95), percentile(99), samples.back(), (size_t)over);
}

} // namespace

int main(int argc, char** argv) {
    const bool partial = argc == 7 && std::string(argv[5]) == "--probe-base-files";
    if (argc != 4 && argc != 5 && !partial)
        invalid("usage: rollback_trial IMAGE SCRIPT TRACE [ARCHIVE [--probe-base-files DIRECTORY]]");
    Trace trace(argv[3], partial);
    driver::Script script;
    std::string problem;
    if (!script.read(argv[2], problem) || script.id != trace.script) invalid("input script mismatch");
    os::Options opts{};
    opts.start_time = trace.time;
    if (argc >= 5) opts.game = argv[4];
    if (partial) {
        opts.probe_update_only = true;
        opts.partial_archives = argv[6];
        std::fputs("Diagnostic only. Incomplete base title. No match approval.\n", stderr);
    }
    if (!driver::start(argv[1], opts)) fail(0, "boot", "image");
    if (driver::hashes().memory != trace.initial) fail(0, "boot", "start_memory");
    driver::Pads current{};
    size_t next = 0;
    std::vector<Pads> inputs;
    inputs.reserve(trace.rows.size());
    for (Frame f = 0; f < trace.from + trace.rows.size(); ++f) {
        while (next < script.changes.size() && script.changes[next].frame == f) {
            const auto& change = script.changes[next++];
            current.player[change.player] = change.pad;
        }
        if (f < trace.from) {
            check_step(f, "preroll", driver::step(current));
        } else {
            for (const auto& pad : current.player)
                if (pad.kind == os::PadKind::None) fail(f, "input", "disconnected");
            inputs.push_back(current);
        }
    }
    run(trace, inputs);
    return 0;
}
