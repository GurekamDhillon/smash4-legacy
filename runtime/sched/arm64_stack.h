// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace sched {
// Layout consumed by the ARM64 reload in fiber_switch.S. Use the same
// initializer for the scheduler and the freestanding target smoke test.
template<class Word>
inline Word* prepare_arm64_stack(Word* top, Word entry) {
    static_assert(sizeof(Word) == 8);
    constexpr int frame_words = 176 / 8;
    auto* frame = top - frame_words;
    for (int i = 0; i < frame_words; ++i) frame[i] = 0;
    frame[11] = entry;  // x30 is the first return PC. FPCR starts at zero.
    return frame;
}
}
