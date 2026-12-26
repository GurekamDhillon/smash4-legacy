// SPDX-License-Identifier: GPL-3.0-or-later
// The fixture's draw list is self-contained. Retail commands can contain
// pointers to mutable guest resources and must never be replayed this way.
#pragma once
#include "../host/pcm_pipe.h"
#include "../runtime/gfx/commands.h"
#include <span>

namespace launcher::io {
struct AudioBlock {
    sound::Device device;
    std::array<int16_t, 2 * sound::PAIRS> samples;
};

// Both spans live only for the duration of present(). A consumer must copy
// anything it needs later. No guest pointers or predicted frames are exposed.
struct ConfirmedFrame {
    int number;
    std::span<const uint32_t> commands;
    std::span<const AudioBlock> audio;
};

struct Presenter {
    virtual ~Presenter() = default;
    virtual bool present(const ConfirmedFrame&) = 0;
};

// Only a memory consumer is enabled. Exercise both channel queues without
// opening an output device, touching the desktop, or invoking a renderer.
class MutedPresenter final : public Presenter {
    host::PcmPipe<1024> tv{sound::TV}, gamepad{sound::GAMEPAD};
public:
    int presented = 0, tv_blocks = 0, pad_blocks = 0;
    uint64_t drawn = 0, heard = 0;
    bool present(const ConfirmedFrame& frame) override {
        if (frame.number != presented + 1) return false;
        drawn = heard = 0;
        for (uint32_t word : frame.commands) {
            drawn = (drawn ^ word) * 0x100000001B3ull;
            drawn ^= drawn >> 31;
        }
        for (const auto& block : frame.audio) {
            auto& queue = block.device == sound::TV ? tv : gamepad;
            if (!queue.submit(block.device, block.samples.data())) return false;
            std::array<int16_t, 2 * sound::PAIRS> received;
            if (queue.pull(received.data(), sound::PAIRS) != sound::PAIRS || received != block.samples)
                return false;
            for (int16_t sample : received) {
                heard = (heard ^ uint16_t(sample) ^ (uint64_t(block.device) << 16)) * 0x100000001B3ull;
                heard ^= heard >> 31;
            }
            if (block.device == sound::TV) ++tv_blocks;
            else ++pad_blocks;
        }
        ++presented;
        return true;
    }
};

template<size_t Capacity>
class OrderedOutput {
    struct Picture {
        int number = 0;
        size_t count = 0;
        std::array<uint32_t, 4> words{};
    };
    std::array<Picture, Capacity> pictures{};
    std::array<AudioBlock, 16> blocks{};
    size_t used = 0;
    int current = 0, released = 0;
    bool failed = false;
    bool reject() { failed = true; return false; }
public:
    int replaced = 0;
    // A new advance can immediately replay the last frame from the prior
    // advance. Reset the write cursor even when the frame number is unchanged.
    void begin_tick() { current = 0; }
    bool ok() const { return !failed; }
    bool draw(int n, const uint32_t* words, size_t count) {
        if (failed || n <= released || size_t(n - released) > Capacity || !words || !count)
            return reject();
        auto& picture = pictures[n % Capacity];
        if (current != n) {
            if (picture.number == n) ++replaced;
            picture.number = current = n;
            picture.count = 0;
        }
        if (count > picture.words.size() - picture.count) return reject();
        std::copy_n(words, count, picture.words.data() + picture.count);
        picture.count += count;
        return true;
    }
    // DriverMatch delivers the corrected PCM blocks immediately before its
    // confirmed frame observer. They are held until the corresponding swap.
    bool audio(sound::Device device, const int16_t* samples) {
        if (failed || !samples || used >= blocks.size() ||
            (device != sound::TV && device != sound::GAMEPAD)) return reject();
        auto& block = blocks[used++];
        block.device = device;
        std::copy_n(samples, block.samples.size(), block.samples.begin());
        return true;
    }
    bool publish(int n, uint32_t swaps, Presenter& sink) {
        if (failed || n != released + 1 || swaps != uint32_t(n)) return reject();
        const auto& picture = pictures[n % Capacity];
        // The fixture emits exactly ALPHA_TEST(value, threshold), SWAP.
        // Reject all other streams, missing pictures and malformed lengths.
        if (picture.number != n || picture.count != picture.words.size() ||
            picture.words[0] != gfx::head(gfx::ALPHA_TEST, 2) ||
            picture.words[3] != gfx::head(gfx::SWAP, 0)) return reject();
        size_t tv = 0;
        for (size_t i = 0; i < used; ++i) tv += blocks[i].device == sound::TV;
        if (tv < 5 || tv * 2 != used || !sink.present({n, picture.words, {blocks.data(), used}}))
            return reject();
        released = n;
        used = 0;
        return true;
    }
};
} // namespace launcher::io
