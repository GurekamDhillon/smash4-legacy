// SPDX-License-Identifier: GPL-3.0-or-later
// A single simulation thread owns the driver and its sound callback. A mixer
// callback only copies into fixed storage. The host may queue a completed
// frame for playback after all of its inputs have become final.
#pragma once
#include "../runtime/sound/output.h"
#include <array>
#include <cstring>

namespace host {
class ConfirmedAudio {
    using Sink = decltype(sound::sink);
    static constexpr unsigned capacity = 16;
    struct Block {
        sound::Device device;
        int16_t samples[2 * sound::PAIRS];
    };
    struct Frame {
        int number = 0;
        unsigned count = 0;
        // 16.683 ms contains up to six 3 ms calls per device. Leave room
        // for a startup boundary, and fail explicitly if the budget changes.
        std::array<Block, 16> blocks;
    };
    inline static ConfirmedAudio* owner = nullptr;
    std::array<Frame, capacity> frames;
    Sink previous = nullptr;
    Frame* writing = nullptr;
    int released = 0;
    bool failed = false;

    static void collect(sound::Device d, const int16_t* data) {
        auto& s = *owner;
        if (s.previous) s.previous(d, data);  // keep the driver's per-frame hash
        Frame* f = s.writing;
        if (!f || f->count == f->blocks.size()) {
            s.failed = true;
            return;
        }
        Block& b = f->blocks[f->count++];
        b.device = d;
        std::memcpy(b.samples, data, sizeof b.samples);
    }

public:
    ConfirmedAudio() = default;
    ConfirmedAudio(const ConfirmedAudio&) = delete;
    ConfirmedAudio& operator=(const ConfirmedAudio&) = delete;
    ~ConfirmedAudio() {
        if (owner == this) {
            if (sound::sink == collect) sound::sink = previous;
            owner = nullptr;
        }
    }
    // Install after driver::start and release before replacing the driver.
    bool install() {
        if (owner) return false;
        owner = this;
        previous = sound::sink;
        sound::sink = collect;
        return true;
    }
    // Frame numbers start at one. A replay replaces all provisional samples
    // for that frame, even when the corrected frame is silent.
    bool begin(int n) {
        if (owner != this || sound::sink != collect || failed || writing ||
            n <= released || n - released > int(capacity)) return false;
        writing = &frames[n % capacity];
        writing->number = n;
        writing->count = 0;
        return true;
    }
    bool finish() {
        if (!writing) return false;
        writing = nullptr;
        return !failed && sound::sink == collect;
    }
    template<class Consume>
    bool publish(int n, Consume consume) {
        if (failed || writing || n <= 0 || n != released + 1) return false;
        Frame& f = frames[n % capacity];
        if (f.number != n) return false;
        released = n;
        for (unsigned i = 0; i < f.count; ++i) {
            auto& b = f.blocks[i];
            consume(b.device, static_cast<const int16_t*>(b.samples));
        }
        return true;
    }
};
} // namespace host
