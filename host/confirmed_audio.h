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
    bool discarding = false;

    static void collect(sound::Device d, const int16_t* data) {
        auto& s = *owner;
        // The saved listener may already be connected to the speakers.
        // Only the reversible driver digest can see speculative and redraw PCM.
        if (sound::driver_digest) sound::driver_digest(d, data);
        if (s.discarding) return;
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
    // A renderer rebuild may step an already released frame again. Keep the
    // driver's hash callback installed, without touching a pending ring slot.
    bool discard_step(auto step) {
        if (owner != this || sound::sink != collect || failed || writing || discarding) return false;
        struct Scope {
            ConfirmedAudio& audio;
            ~Scope() {
                audio.discarding = false;
                if (sound::sink != collect) audio.failed = true;
            }
        } scope{*this};
        discarding = true;
        return step() && !failed && sound::sink == collect;
    }
    // Frame numbers start at one. A replay replaces all provisional samples
    // for that frame, even when the corrected frame is silent.
    bool begin(int n) {
        if (owner != this || sound::sink != collect || failed || writing || discarding ||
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
        if (owner != this || sound::sink != collect || failed || writing || discarding ||
            n <= 0 || n != released + 1) return false;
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
