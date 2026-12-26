// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic change-to-command probe, independent of GPU, TV and device latency.
#include "../../host/driver_pad.h"
#include "../../host/preview.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
using namespace host;
constexpr int attempts = 300;
struct Commands {
    std::array<uint32_t, 4096> data{};
    size_t size = 0;
    void push(const uint32_t* p, size_t n) {
        if (n > data.size() - size) std::abort();
        std::copy_n(p, n, data.begin() + size);
        size += n;
    }
    bool operator==(const Commands& other) const {
        return size == other.size && std::equal(data.begin(), data.begin() + size, other.data.begin());
    }
};
Commands* stream;
auto backend = gfx::sink;
void tap(const uint32_t* p, size_t n) {
    stream->push(p, n);
    backend(p, n);
}
void check(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL response: %s\n", why); std::exit(1); }
}
void read(os::Pad& pad, float stick) {
    pad.left_x = stick;
    pad_wire::Bytes packed;
    check(pad_wire::pack(pad, packed) && pad_wire::unpack(packed, pad), "device precision");
}
int64_t cost(Clock::time_point from) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - from).count();
}
void describe(const char* test, int port, std::vector<int64_t>& ns) {
    check(ns.size() == attempts, "missing sample");
    std::sort(ns.begin(), ns.end());
    std::printf("PASS P%d %s %d changed streams on tick 1, submission us p50=%.2f p99=%.2f\n",
                port+1, test, attempts, ns[attempts/2-1]/1000., ns[attempts*99/100-1]/1000.);
}
void test(const char* image, int port) {
    check(driver::start(image, {}), "boot");
    driver::Pads neutral{};
    neutral.player[0].kind = os::PadKind::GameCube;
    neutral.player[1].kind = os::PadKind::Pro;
    for (int i = 0; i < 32; ++i) check(driver::step(neutral) == driver::Step::Done, "warmup");
    backend = gfx::sink;
    gfx::sink = tap;
    std::array<uint32_t, 4096> scratch;
    Preview preview(scratch);
    std::vector<int64_t> direct, early;
    for (int k = 0; k < attempts; ++k) {
        auto frame = driver::frame();
        auto prior = driver::hashes();
        driver::capture();
        Commands normal, live, predicted;
        stream = &normal;
        check(driver::step(neutral) == driver::Step::Done && normal.size, "neutral");
        auto after = driver::hashes();
        check(driver::restore(frame), "restore neutral");
        const float value = k % 2 ? .81f : -.78f;
        auto held = neutral;
        auto run = [&] {
            held = neutral;
            live.size = 0;
            stream = &live;
            auto begin = Clock::now();
            read(held.player[port], value);
            auto step = driver::step(held);
            auto elapsed = cost(begin);
            check(step == driver::Step::Done && !(live == normal) && live.size, "no same-tick response");
            direct.push_back(elapsed);
            check(driver::restore(frame) && driver::hashes() == prior, "direct restore");
        };
        auto guess = [&] {
            held = neutral;
            auto begin = Clock::now();
            read(held.player[port], value);
            auto result = preview.run(held, [&](auto words) { predicted.push(words.data(), words.size()); });
            auto elapsed = cost(begin);
            check(result == Preview::Result::Shown && driver::hashes() == prior, "preview restore");
            early.push_back(elapsed);
        };
        if (k % 2) { run(); guess(); } else { guess(); run(); }
        check(predicted == live, "extra display tick gave different commands");
        stream = &live;
        live.size = 0;
        check(driver::step(neutral) == driver::Step::Done && driver::hashes() == after && normal == live,
              "input leaked into confirmed state");
    }
    gfx::sink = backend;
    stream = nullptr;
    describe("direct", port, direct);
    describe("preview plus restore", port, early);
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    test(argv[1], 0);
    test(argv[1], 1);
}
