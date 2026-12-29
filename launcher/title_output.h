// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../net/driver_match.h"

namespace launcher::title {
// A guest tick can have zero, one, or several swaps. Never replay a command
// list whose resource addresses point into a different guest frame. The
// driver's draw digest and swap counter already belong to the corrected tick.
class Confirmed {
    uint64_t pending = 0;
    uint32_t swaps = 0;
    int tv = 0, pad = 0;
    bool healthy = true;
public:
    int frames = 0, tv_blocks = 0, pad_blocks = 0;
    uint64_t drawn = 0, heard = 0;
    bool ok() const { return healthy && tv == 0 && pad == 0; }
    uint32_t pictures() const { return swaps; }
    void audio(sound::Device device, const int16_t* pcm) {
        // sound_frame emits TV then GamePad without yielding. A leading
        // silent TV block leaves the zero-seeded digest unchanged, so a
        // digest alone cannot detect its loss or duplication.
        const auto expected = tv == pad ? sound::TV : sound::GAMEPAD;
        if (!healthy || !pcm || tv + pad >= 16 || device != expected) {
            healthy = false;
            return;
        }
        ++(device == sound::TV ? tv : pad);
        for (int i = 0; i < sound::PAIRS * 2; ++i) {
            pending = (pending ^ uint16_t(pcm[i]) ^ (uint64_t(device) << 16)) * 0x100000001B3ull;
            pending ^= pending >> 31;
        }
    }
    bool accept(const s4net::Completed& f) {
        if (!healthy || tv != pad || f.number != frames + 1 || f.pictures < swaps ||
            f.hashes.heard != pending) {
            healthy = false;
            return false;
        }
        swaps = f.pictures;
        drawn = f.hashes.drawn;
        heard = pending;
        pending = 0;
        tv_blocks += tv;
        pad_blocks += pad;
        tv = pad = 0;
        ++frames;
        return true;
    }
};
} // namespace launcher::title
