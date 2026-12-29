// SPDX-License-Identifier: GPL-2.0-or-later
// Single-session, one-way delay at the receive boundary for network tests.
#pragma once
#include "input_transport.h"
#include "session_security.h"
#include <cstring>
#include <memory>

namespace mu_net {
class InputDelay final : public Link {
public:
    static constexpr size_t capacity = 256;

    explicit InputDelay(Link& inner, uint64_t delay_us = 0)
        : inner_(inner), delay_(delay_us), slots_(delay_us ? new Packet[capacity] : nullptr) {}

    bool send(uint8_t channel, const uint8_t* data, size_t size, bool reliable) override {
        return active() && inner_.send(channel, data, size, reliable);
    }

    void poll(uint64_t now_us, const Receiver& receive) override {
        if (!active()) return;
        if (!delay_) {
            inner_.poll(now_us, receive);
            return;
        }
        if (now_us < prior_) {
            reject("Input delay clock went backwards");
            return;
        }
        prior_ = now_us;
        // Release packets already due before admitting another burst. Subtract
        // timestamps instead of forming a deadline that might wrap.
        while (count_) {
            const auto& p = slots_[first_];
            if (now_us - p.arrival < delay_) break;
            first_ = (first_ + 1) % capacity;
            --count_;
            ++delivered_;
            receive(kChannelInput, p.bytes, p.size);
            if (!active()) return;
        }
        inner_.poll(now_us, [&](uint8_t channel, const uint8_t* data, size_t size) {
            if (!active()) return;
            if (channel != kChannelInput) {
                // Handshake verification pins a path inside the connector's
                // callback. Never defer that callback or retain its buffer.
                receive(channel, data, size);
                return;
            }
            if (!data || !size || size > kMaxPacket) {
                reject("Invalid delayed input packet");
                return;
            }
            if (count_ == capacity) {
                reject("Input delay capacity exceeded");
                return;
            }
            auto& p = slots_[(first_ + count_) % capacity];
            p.arrival = now_us;
            p.size = size;
            std::memcpy(p.bytes, data, size);
            ++queued_;
            if (++count_ > peak_) peak_ = count_;
        });
    }

    bool connected() const override { return active() && inner_.connected(); }
    bool failed(std::string* why) const override {
        if (!error_) return inner_.failed(why);
        if (why) *why = error_;
        return true;
    }
    uint32_t generation() const override { return inner_.generation(); }
    void pin_path() override { inner_.pin_path(); }
    void flush() override { if (active()) inner_.flush(); }
    void close() override {
        if (closed_) return;
        closed_ = true;
        count_ = 0;
        inner_.close();
    }
    uint64_t queued() const { return queued_; }
    uint64_t delivered() const { return delivered_; }
    size_t peak() const { return peak_; }
    bool rejected() const { return error_ != nullptr; }
    size_t pending() const { return count_; }

private:
    struct Packet {
        uint64_t arrival;
        size_t size;
        uint8_t bytes[kMaxPacket];
    };
    bool active() const { return !closed_ && !error_; }
    void reject(const char* reason) {
        error_ = reason;
        count_ = 0;
    }
    Link& inner_;
    uint64_t delay_;
    std::unique_ptr<Packet[]> slots_;
    uint64_t prior_ = 0, queued_ = 0, delivered_ = 0;
    size_t first_ = 0, count_ = 0, peak_ = 0;
    const char* error_ = nullptr;
    bool closed_ = false;
};
} // namespace mu_net
