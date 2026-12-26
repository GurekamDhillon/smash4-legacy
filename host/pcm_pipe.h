// SPDX-License-Identifier: GPL-3.0-or-later
// One simulation producer, one device consumer. No allocation or waits in either.
// Counts are stereo pairs. Stop both sides before resetting the queue.
#pragma once
#include "../runtime/sound/output.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

namespace host {
template<size_t Capacity = 16384>
class PcmPipe {
    static_assert(Capacity >= sound::PAIRS && !(Capacity & (Capacity - 1)));
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::array<int16_t, Capacity * 2> samples{};
    alignas(64) std::atomic<uint64_t> write{0}, lost{0};
    alignas(64) std::atomic<uint64_t> read{0}, missing{0};
    const sound::Device chosen;
public:
    explicit PcmPipe(sound::Device device = sound::TV) : chosen(device) {}
    uint64_t dropped() const { return lost.load(std::memory_order_relaxed); }
    uint64_t silenced() const { return missing.load(std::memory_order_relaxed); }
    void clear() {
        read = write = 0;
        lost = missing = 0;
    }
    bool submit(sound::Device device, const int16_t* block) {
        if (device != chosen) return true;
        const auto cursor = write.load(std::memory_order_relaxed);
        if (cursor - read.load(std::memory_order_acquire) > Capacity - sound::PAIRS) {
            lost.fetch_add(sound::PAIRS, std::memory_order_relaxed);
            return false;
        }
        const size_t offset = cursor % Capacity;
        const size_t first = std::min<size_t>(sound::PAIRS, Capacity - offset);
        std::memcpy(samples.data() + 2 * offset, block, 2 * first * sizeof(int16_t));
        std::memcpy(samples.data(), block + 2 * first, 2 * (sound::PAIRS - first) * sizeof(int16_t));
        write.store(cursor + sound::PAIRS, std::memory_order_release);
        return true;
    }
    // Use std::ref(pipe) as the playback callback in DriverMatch or ConfirmedAudio.
    void operator()(sound::Device device, const int16_t* block) { submit(device, block); }
    size_t pull(int16_t* output, size_t pairs) {
        if (!pairs) return 0;
        const auto cursor = read.load(std::memory_order_relaxed);
        const size_t have = std::min<uint64_t>(pairs, write.load(std::memory_order_acquire) - cursor);
        const size_t offset = cursor % Capacity;
        const size_t first = std::min(have, Capacity - offset);
        std::memcpy(output, samples.data() + 2 * offset, 2 * first * sizeof(int16_t));
        std::memcpy(output + 2 * first, samples.data(), 2 * (have - first) * sizeof(int16_t));
        read.store(cursor + have, std::memory_order_release);
        if (have < pairs) {
            std::fill(output + 2 * have, output + 2 * pairs, int16_t(0));
            missing.fetch_add(pairs - have, std::memory_order_relaxed);
        }
        return have;
    }
};
} // namespace host
