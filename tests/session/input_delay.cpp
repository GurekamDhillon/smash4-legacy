// SPDX-License-Identifier: GPL-3.0-or-later
// Virtual clock, in-memory traffic only. No sleeps or network setup.
#include "../../net/input_delay.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace mu_net;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Input delay failed at %d\n", __LINE__); std::exit(1); } } while (0)

struct Wire final : Link {
    size_t burst = 0, bytes = 1;
    uint8_t next = 1;
    bool control = false, inside = false, pinned = false, flushed = false, closed = false;
    bool send(uint8_t ch, const uint8_t* p, size_t n, bool reliable) override {
        return ch == kChannelInput && !reliable && n == 1 && *p == 42;
    }
    void poll(uint64_t, const Receiver& emit) override {
        inside = true;
        // Reuse one receive buffer. The delay layer must own its copies.
        uint8_t data[kMaxPacket+1]{};
        for (size_t i = 0; i < burst; ++i) {
            data[0] = next++;
            emit(kChannelInput, data, bytes);
        }
        if (control) {
            data[0] = 0;
            emit(kChannelControl, data, 1);
        }
        burst = 0;
        control = inside = false;
    }
    bool connected() const override { return !closed; }
    uint32_t generation() const override { return 3; }
    void pin_path() override { CHECK(inside); pinned = true; }
    void flush() override { flushed = true; }
    void close() override { CHECK(!closed); closed = true; }
};

void normal(uint64_t us) {
    Wire source;
    InputDelay link(source, us);
    const uint8_t out = 42;
    CHECK(link.connected() && link.generation() == 3);
    CHECK(link.send(kChannelInput, &out, 1, false));
    link.flush();
    CHECK(source.flushed);
    int received = 0;
    auto receive = [&](uint8_t channel, const uint8_t* data, size_t n) {
        CHECK(n == 1);
        if (channel == kChannelControl) {
            link.pin_path();
            CHECK(*data == 0);
        } else {
            CHECK(channel == kChannelInput && *data == ++received);
        }
    };
    source.burst = 2;
    source.control = true;
    link.poll(7, receive);
    CHECK(source.pinned);
    if (us) {
        CHECK(!received && link.pending() == 2);
        source.burst = 1;
        link.poll(8, receive);
        link.poll(6+us, receive);
        CHECK(!received && link.pending() == 3);
        link.poll(7+us, receive);
        CHECK(received == 2 && link.pending() == 1);
        link.poll(8+us, receive);
        CHECK(received == 3 && link.delivered() == 3 && link.queued() == 3 && link.peak() == 3);
    } else {
        CHECK(received == 2 && !link.queued() && !link.delivered() && !link.peak());
    }
    CHECK(!link.pending() && !link.failed(nullptr));
}
} // namespace

int main() {
    for (auto ms : {0, 40, 80, 120}) normal(ms * 1000);

    Wire wire;
    InputDelay delay(wire, 5);
    unsigned received = 0;
    auto count = [&](uint8_t, const uint8_t* p, size_t n) {
        CHECK(n == kMaxPacket && *p == uint8_t(++received));
    };
    wire.bytes = kMaxPacket;
    wire.burst = InputDelay::capacity;
    delay.poll(0, count);
    CHECK(!received && delay.pending() == InputDelay::capacity);
    wire.burst = 2;
    delay.poll(5, count);
    CHECK(received == InputDelay::capacity && delay.pending() == 2);
    delay.poll(10, count);
    CHECK(received == InputDelay::capacity + 2 && delay.peak() == InputDelay::capacity);
    wire.burst = InputDelay::capacity + 1;
    delay.poll(11, count);
    std::string reason;
    CHECK(!delay.connected() && delay.failed(&reason) && !reason.empty());
    CHECK(delay.peak() == InputDelay::capacity && !delay.pending());
    delay.poll(16, count);
    CHECK(received == InputDelay::capacity + 2);

    auto unexpected = [](uint8_t, const uint8_t*, size_t) { CHECK(false); };
    for (size_t bytes : {size_t(0), kMaxPacket + 1}) {
        Wire invalid;
        InputDelay bad(invalid, 1);
        invalid.bytes = bytes;
        invalid.burst = 1;
        bad.poll(0, unexpected);
        CHECK(bad.failed(nullptr) && !bad.queued());
    }
    Wire clock;
    InputDelay rollover(clock, 5);
    clock.burst = 1;
    rollover.poll(UINT64_MAX - 2, unexpected);
    rollover.poll(UINT64_MAX, unexpected);
    CHECK(rollover.pending() == 1);
    rollover.poll(0, unexpected);
    CHECK(rollover.failed(nullptr));

    Wire ending;
    InputDelay last(ending, 1);
    ending.burst = 2;
    last.poll(0, unexpected);
    last.poll(1, [&](uint8_t, const uint8_t*, size_t) { last.close(); });
    last.close();
    CHECK(last.delivered() == 1 && !last.pending() && ending.closed);
    std::puts("PASS input timing, ownership, control pin, queue bounds and shutdown");
}
