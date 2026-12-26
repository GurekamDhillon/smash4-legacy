// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../host/preview.h"
#include "../../host/confirmed_audio.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using namespace host;
using R = Preview::Result;
using Work = DisplayClock::Work;
using Clock = std::chrono::steady_clock;
constexpr unsigned steps = 600;
void require(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "FAIL at step %llu: %s\n", (unsigned long long)driver::frame(), reason);
        std::exit(1);
    }
}
driver::Pads sample(unsigned n) {
    driver::Pads pads{};
    pads.player[0] = {os::PadKind::GameCube, n % 13 == 0 ? os::PAD_A : 0u, n % 3 ? .7f : -.6f};
    pads.player[1] = {os::PadKind::Pro, n % 2 ? os::PAD_B : 0u, n % 2 ? .3f : -.8f};
    return pads;
}
void inspect(std::span<const uint32_t> stream) {
    unsigned swaps = 0;
    while (stream.size()) {
        uint32_t header = stream.front();
        auto length = 1u + (header & 4095u);
        require((header & 0xff000000) == gfx::MARK && length <= stream.size(), "invalid command");
        swaps += ((header >> 12) & 4095) == gfx::SWAP;
        stream = stream.subspan(length);
    }
    require(swaps == 1, "preview swap count");
}
struct Record { driver::Hashes hash; uint32_t pictures; };
void run(const char* image, unsigned hz, std::vector<Record>& baseline) {
    require(DisplayClock::completed(1001ull * hz, hz) == 60000, "cadence drift");
    require(driver::start(image, {}), "boot");
    std::array<uint32_t, 4096> space;
    Preview preview(space);
    ConfirmedAudio audio;
    require(audio.install(), "install audio");
    auto original_sound = sound::sink;
    auto original_draw = gfx::sink;
    unsigned shown = 0, blocks = 0, missing = 0;
    std::vector<int64_t> costs;
    for (unsigned period = 1; driver::frame() < steps; ++period) {
        auto frame = unsigned(driver::frame());
        require(period <= hz * 11, "clock stalled");
        auto pads = sample(frame);
        auto work = DisplayClock::plan(period, hz, frame, 4000, 1000);
        if (work == Work::Skip) continue;
        if (work == Work::Advance) {
            require(audio.begin(frame+1) && driver::step(pads) == driver::Step::Done && audio.finish(), "step");
            require(audio.publish(frame+1, [&](sound::Device, const int16_t*) { ++blocks; }), "audio commit");
            if (hz == 60) baseline.push_back({driver::hashes(), driver::pictures()});
            else require(baseline.at(frame).hash == driver::hashes() &&
                         baseline.at(frame).pictures == driver::pictures(), "changed authoritative path");
            continue;
        }
        const auto before = driver::hashes();
        const auto swaps = driver::pictures();
        auto restored = [&] {
            require(sound::sink == original_sound && gfx::sink == original_draw && driver::frame() == frame &&
                    driver::pictures() == swaps && driver::hashes() == before, "preview leaked");
        };
        pads.player[0].left_x *= -1;
        pads.player[1].left_x *= -1;
        auto start = Clock::now();
        auto r = preview.run(pads, [&](auto commands) {
            inspect(commands);
            require(!sound::sink && preview.run(pads, inspect) == R::Failed, "reentrant preview");
            ++shown;
        });
        costs.push_back(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
        require(r == R::Shown || r == R::NoPicture, "preview error");
        missing += r == R::NoPicture;
        restored();
        if (frame == 50) {
            Preview tiny(std::span<uint32_t>(space.data(), 1));
            require(tiny.run(pads, inspect) == R::TooLarge, "truncated render");
            restored();
            bool caught = false;
            try { preview.run(pads, [](auto) { throw 42; }); } catch (int e) { caught = e == 42; }
            require(caught, "renderer exception lost");
            restored();
            pads.player[0].buttons = os::PAD_A | os::PAD_PLUS;
            require(preview.run(pads, inspect) == R::Failed, "guest exit");
            restored();
        }
    }
    require((hz == 60 && !shown && !missing) || (hz >= 120 && shown >= steps - 5), "preview count");
    static unsigned reference_blocks;
    if (hz == 60) reference_blocks = blocks;
    require(blocks == reference_blocks, "speculative output");
    std::sort(costs.begin(), costs.end());
    auto p = [&](size_t pct) { return costs.empty() ? 0ll : (long long)costs[(costs.size()-1)*pct/100]; };
    std::printf("PASS %u Hz, %u ticks, %u previews, %u without swap, %u committed PCM blocks, "
                "preview CPU wall us p50=%lld p99=%lld\n", hz, steps, shown, missing, blocks, p(50), p(99));
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    require(DisplayClock::plan(1, 0, 0, 4, 1) == Work::Skip &&
            DisplayClock::plan(1, 120, 0, 4, 4) == Work::Skip &&
            DisplayClock::plan(3, 120, 0, 1, 4) == Work::Advance, "budget priority");
    std::vector<Record> baseline;
    for (unsigned hz : {60u, 120u, 144u, 240u}) run(argv[1], hz, baseline);
}
