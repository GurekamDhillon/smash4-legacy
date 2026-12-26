// SPDX-License-Identifier: GPL-3.0-or-later
// Call between simulation ticks. A renderer may sample guest resources only
// inside the callback, before the driver restores the authoritative frame.
#pragma once
#include "../runtime/driver/driver.h"
#include "../runtime/gfx/commands.h"
#include "../runtime/sound/output.h"
#include <algorithm>
#include <span>

namespace host {
struct DisplayClock {
    // Completed simulation steps at the end of a fixed-rate display period.
    // Integer arithmetic avoids a half-frame drift every few seconds.
    static uint64_t completed(uint64_t period, uint32_t hz) {
        if (!hz) return 0;
        auto divisor = uint64_t(hz) * 1001;
        return period / divisor * 60000 + period % divisor * 60000 / divisor;
    }
    enum class Work { Skip, Preview, Advance };
    static Work plan(uint64_t period, uint32_t hz, uint64_t frame, uint64_t spare_us, uint64_t cost_us) {
        if (!hz || hz < 60) return Work::Skip;
        if (completed(period, hz) > frame) return Work::Advance;
        if (hz < 120 || cost_us >= spare_us) return Work::Skip;
        return Work::Preview;
    }
};

class Preview {
    inline static Preview* current = nullptr;
    std::span<uint32_t> storage;
    size_t written = 0;
    bool overflow = false;
    static void copy(const uint32_t* words, size_t count) {
        auto& p = *current;
        if (count > p.storage.size() - p.written) { p.overflow = true; return; }
        std::copy_n(words, count, p.storage.data() + p.written);
        p.written += count;
    }
    struct Restore {
        decltype(gfx::sink) draw = gfx::sink;
        decltype(sound::sink) audio = sound::sink;
        uint64_t frame = driver::frame();
        bool live = true;
        bool finish() {
            gfx::sink = draw;
            sound::sink = audio;
            current = nullptr;
            live = false;
            return driver::restore(frame);
        }
        ~Restore() { if (live) finish(); }
    };
public:
    enum class Result { Shown, NoPicture, TooLarge, Failed };
    explicit Preview(std::span<uint32_t> words) : storage(words) {}

    template<class Render>
    Result run(const driver::Pads& pads, Render render) {
        if (current) return Result::Failed;
        const uint32_t before = driver::pictures();
        driver::capture();
        Restore guard;
        written = 0;
        overflow = false;
        current = this;
        // The game still runs the mixer. Suppress its host output only.
        sound::sink = nullptr;
        gfx::sink = copy;
        auto result = Result::NoPicture;
        if (driver::step(pads) != driver::Step::Done) result = Result::Failed;
        else if (overflow) result = Result::TooLarge;
        else if (written && driver::pictures() == before + 1) {
            render(std::span<const uint32_t>(storage.data(), written));
            result = Result::Shown;
        }
        return guard.finish() && driver::pictures() == before ? result : Result::Failed;
    }
};
} // namespace host
