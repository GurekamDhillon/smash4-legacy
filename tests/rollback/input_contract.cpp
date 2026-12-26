// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../host/driver_pad.h"
#include "../../net/input_transport.cpp"  // standalone test, see peer_trial.cpp
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace host::pad_wire;
using namespace mu_net;
using Packet = std::vector<uint8_t>;
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    std::exit(1);
}
void round_trip(Values p) {
    Bytes wire, back;
    Values actual;
    os::Pad guest;
    check(encode(p, wire) && decode(wire.data(), actual) && actual == p, "integer round trip");
    check(unpack(wire, guest) && pack(guest, back) && wire == back, "driver round trip");
}
void codec() {
    Values v{3, 65537, {-100, 100, -1, 1}, {100, 57}};
    Bytes wire;
    check(encode(v, wire) && wire == Bytes{88,165,55,67,87,83,1,106}, "wire byte order");
    for (unsigned kind = 0; kind < 4; ++kind) {
        v.kind = kind;
        for (unsigned buttons = 0; buttons <= buttons_mask; ++buttons) {
            v.buttons = buttons;
            round_trip(v);
        }
    }
    for (auto& value : v.axes)
        for (int n = -100; n <= 100; ++n) { value = n; round_trip(v); }
    for (auto& value : v.triggers)
        for (int n = 0; n <= 100; ++n) { value = n; round_trip(v); }
    check(!encode(Values{4}, wire) && !encode(Values{0, 1 << 17}, wire), "bad kind or button");
    v.triggers[1] = -1;
    check(!encode(v, wire), "negative trigger");
    os::Pad input{};
    input.left_x = std::numeric_limits<float>::quiet_NaN();
    check(!pack(input, wire), "NaN input");
    input.left_x = 1.01f;
    check(!pack(input, wire), "axis overflow");
    input.left_x = -0.789f;
    check(pack(input, wire) && decode(wire.data(), v) && v.axes[0] == -79, "hardware quantization");
    check(encode({}, wire) && wire == Bytes{}, "empty wire is not neutral");
    wire[7] = 0x80;
    check(!decode(wire.data(), v), "noncanonical wire");
}
void messages() {
    InputTransport a, b;
    Packet one, two, reply;
    Bytes neutral{}, pressed, result;
    check(encode({3, 65537}, pressed), "pressed");
    a.reset(16683);
    b.reset(16683);
    a.build_sample(1, pressed.data(), one);
    check(b.on_message(one.data(), one.size(), 1, reply) && b.samples().entries().empty(), "opt out");
    b.set_accept_samples(true);
    a.build_sample(1, neutral.data(), two);
    check(b.on_message(two.data(), two.size(), 2, reply) &&
          b.on_message(one.data(), one.size(), 3, reply), "reordered release");
    const auto* pending = b.samples().best(1, 0);
    check(pending && std::memcmp(pending->pad, neutral.data(), neutral.size()) == 0 &&
          !b.remote_latest(), "outdated sample accepted or confirmed");
    one[14] |= 128;
    check(!b.on_message(one.data(), one.size(), 4, reply), "invalid sample");
    check(!a.commit(2, neutral.data()) && a.commit(1, neutral.data()) &&
          !a.commit(1, pressed.data()) && a.commit(2, pressed.data()), "nonconsecutive commit");
    a.build_commit(6, two);
    Packet corrupt = two;
    corrupt[kCommitHeader + kPadWireSize - 1] |= 128;
    check(!b.on_message(corrupt.data(), corrupt.size(), 7, reply) && !b.remote_latest() &&
          !b.stats().commits_received && reply.empty(), "partial acceptance of malformed history");
    check(!b.on_message(two.data(), two.size() - 1, 8, reply), "truncated commit");
    check(b.on_message(two.data(), two.size(), 9, reply) && b.remote_latest() == 2 &&
          b.remote_pad(2, result.data()) && result == pressed, "recovered commit");
    check(a.on_message(reply.data(), reply.size(), 10, one) && a.peer_ack() == 2, "missing ACK");
    std::fill_n(two.begin() + kCommitHeader, kPadWireSize, 0);
    check(b.on_message(two.data(), two.size(), 11, reply) && b.stats().conflicts == 1 &&
          b.remote_pad(2, result.data()) && result == pressed, "conflicting duplicate replaced committed pad");
    b.reset(16683, kGameFrameSpan);
    check(b.on_message(two.data(), two.size(), 12, reply) && b.stats().other_game == 1 &&
          !b.remote_latest() && reply.empty(), "cross-game packet");
    host::early_input::Buffer samples;
    for (int i = 1; i <= 9; ++i) {
        samples.add(i, pressed.data(), i);
        samples.confirm(i, neutral.data());
        samples.drop_through(i);
    }
    check(samples.ignored() && !samples.best(10, 9), "repeatedly worse samples stayed trusted");
    samples.clear();
    check(!samples.ignored() && samples.add(1, pressed.data(), 1), "trust leaked between games");
}
} // namespace

int main() {
    codec();
    messages();
    std::puts("PASS: four controller kinds, 524288 button sets, every analog value, packet validation and sample order");
}
