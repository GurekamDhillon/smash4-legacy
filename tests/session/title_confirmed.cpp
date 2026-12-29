// SPDX-License-Identifier: GPL-3.0-or-later
// In-memory title output only. No driver, audio device or display.
#include "../../launcher/title_output.h"
#include <cstdio>
#include <cstdlib>

namespace {
using launcher::title::Confirmed;
void require(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Title confirmation failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) require((condition), __LINE__)

constexpr int16_t silence[2 * sound::PAIRS]{};
// Independent digest vectors for 144 stereo pairs per device.
static_assert(sound::PAIRS == 144);
constexpr uint64_t one_pair = 0x595f350885027b5bull;
constexpr uint64_t eight_pairs = 0x1700d15f298db927ull;

s4net::Completed frame(int number, uint32_t pictures, uint64_t heard) {
    s4net::Completed f{};
    f.number = number;
    f.pictures = pictures;
    f.hashes.heard = heard;
    f.hashes.drawn = 100 + number;
    return f;
}

void pair(Confirmed& output) {
    output.audio(sound::TV, silence);
    output.audio(sound::GAMEPAD, silence);
}
} // namespace

int main() {
    Confirmed valid;
    CHECK(valid.accept(frame(1, 0, 0))); // boot before sound starts
    pair(valid);
    CHECK(valid.accept(frame(2, 2, one_pair)));
    for (int i = 0; i < 8; ++i) pair(valid);
    CHECK(valid.accept(frame(3, 2, eight_pairs))); // carried picture
    CHECK(valid.ok() && valid.frames == 3 && valid.pictures() == 2);
    CHECK(valid.tv_blocks == 9 && valid.pad_blocks == 9);
    CHECK(valid.heard == eight_pairs && valid.drawn == 103);
    CHECK(!valid.accept(frame(4, 1, 0)));
    CHECK(valid.frames == 3 && valid.pictures() == 2 && valid.drawn == 103);

    Confirmed missing_tv, extra_tv, missing_pad;
    missing_tv.audio(sound::GAMEPAD, silence);
    CHECK(!missing_tv.accept(frame(1, 0, one_pair)));
    extra_tv.audio(sound::TV, silence);
    pair(extra_tv);
    CHECK(!extra_tv.accept(frame(1, 0, one_pair)));
    missing_pad.audio(sound::TV, silence);
    CHECK(!missing_pad.accept(frame(1, 0, 0)));
    for (auto* output : {&missing_tv, &extra_tv, &missing_pad}) {
        CHECK(!output->ok() && !output->accept(frame(1, 0, 0)));
        CHECK(output->frames == 0 && output->tv_blocks == 0 && output->pad_blocks == 0);
    }

    Confirmed skipped, corrupt, overflow;
    CHECK(!skipped.accept(frame(2, 0, 0)));
    pair(corrupt);
    CHECK(!corrupt.accept(frame(1, 0, one_pair ^ 1)));
    for (int i = 0; i < 9; ++i) pair(overflow);
    CHECK(!overflow.accept(frame(1, 0, eight_pairs)));
    std::puts("PASS confirmed title audio pairs, frame order and swap counts");
}
