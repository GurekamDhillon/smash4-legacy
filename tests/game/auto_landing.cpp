// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic decoder output and a test checksum callback. No title data.
#include "../../runtime/os/os.h"
#include "../../runtime/os/auto_landing.h"
#include "../../game/l_cancel.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
namespace overlay = os::auto_landing;
using Bytes = std::vector<uint8_t>;
constexpr uint32_t length = 115063, adler = 0xbd18d9fdu, crc = 0x9bb67f12u;
static_assert(overlay::rows == 65 && overlay::fields == 354 && overlay::size == length);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

void scope() {
    os::Options defaults{};
    CHECK(!defaults.legacy_auto_landing && defaults.valid_landing() && !overlay::enabled);
    const char* games[] = {nullptr, "", "test-title"};
    const char* partial[] = {nullptr, "", "probe-list"};
    for (bool enabled : {false, true}) for (bool legacy : {false, true})
        for (bool update : {false, true}) for (auto game : games) for (auto probe : partial) {
            os::Options o{};
            o.legacy_auto_landing = enabled;
            o.legacy_profile = legacy;
            o.probe_update_only = update;
            o.game = game;
            o.partial_archives = probe;
            const bool full = game && *game && !update && !probe;
            CHECK(o.valid_landing() == (!enabled || (legacy && full)));
        }
}

constexpr unsigned field(unsigned row, unsigned column) { return 13 + row * 1770 + column * 5; }
void put(Bytes& data, unsigned at, uint32_t bits) {
    for (unsigned j = 0; j < 4; ++j) data.at(at + j) = uint8_t(bits >> (24 - 8 * j));
}

// Exercise every integer lag from 1 to 255, including both rounding boundaries.
// Compare the output of every slot against the independent gameplay rule.
Bytes table(bool expected) {
    Bytes data(length);
    for (unsigned i = 0; i < length; ++i) data[i] = uint8_t(31 * i + 7);
    put(data, 9, 65);
    for (unsigned row = 0; row < 65; ++row) {
        data.at(field(row, 0)) = 5;
        put(data, field(row, 0) + 1, row);
        gameplay::Parameters p{};
        float* lag[] = {&p.landingairn_lag, &p.landingairf_lag, &p.landingairb_lag,
                        &p.landingairhi_lag, &p.landingairlw_lag};
        for (unsigned k = 0; k < 5; ++k) *lag[k] = float(1 + (5 * row + k) % 255);
        for (unsigned k = 0; k < 5; ++k) {
            const auto at = field(row, 28 + k);
            data.at(at) = 7;
            const float value = expected ? gameplay::LCancel{}.land(p, gameplay::Aerial(k)) : *lag[k];
            put(data, at + 1, std::bit_cast<uint32_t>(value));
        }
    }
    return data;
}

void invalid(const Bytes& original) {
    auto reject = [](Bytes data) {
        const auto before = data;
        CHECK(!overlay::shorten(data));
        CHECK(data == before);
    };
    for (auto size : {0u, 9u, 12u, 13u, field(64, 32) + 4, length - 1, length + 1}) {
        auto data = original;
        data.resize(size);
        reject(data);
    }
    auto broken = original;
    put(broken, 9, 64);
    reject(broken);
    for (unsigned row : {0u, 32u, 64u}) {
        auto data = original;
        data[field(row, 0)] = 7;
        reject(data);
        data = original;
        put(data, field(row, 0) + 1, (row + 1) % 65);
        reject(data);
        for (unsigned k = 28; k <= 32; ++k) {
            data = original;
            data[field(row, k)] = 5;
            reject(data);
        }
    }
    // A failure at the final lag must leave the preceding 324 untouched.
    for (auto bits : {0u, 0x80000000u, 0x7fc00001u, 0x7f800000u, 0xff800000u,
                      0xbf800000u, 0x43c00000u, 0x43800000u, 0x3fc00000u}) {
        auto data = original;
        put(data, field(64, 32) + 1, bits);
        reject(data);
    }
}

void decode(const Bytes& original) {
    const auto expected = table(true);
    CHECK(original != expected);
    auto data = original;
    unsigned calls = 0;
    auto checksum = [&](uint32_t seed, const uint8_t* p, uint32_t n) {
        ++calls;
        CHECK(!seed && p == data.data() && n == length);
        return data == original ? crc : crc ^ 1u;
    };
    auto full = [&] { return overlay::decoded(data.data(), length, length, adler, checksum); };
    CHECK(!full() && data == original && calls == 0);
    overlay::enabled = true;
    for (auto n : {0u, length - 1, length + 1}) {
        CHECK(!overlay::decoded(data.data(), n, length, adler, checksum));
        CHECK(!overlay::decoded(data.data(), length, n, adler, checksum));
    }
    CHECK(!overlay::decoded(data.data(), length, length, adler ^ 1u, checksum));
    CHECK(calls == 0 && data == original);
    data[3] ^= 1; // structurally valid, wrong fingerprint
    const auto changed = data;
    CHECK(!full() && data == changed && calls == 1);
    data = original;
    CHECK(full() && data == expected && calls == 2);
    CHECK(!full() && data == expected && calls == 3);
    data = original; // a replayed decode at the same address
    CHECK(full() && data == expected && calls == 4);
    overlay::enabled = false;
    data = original;
    CHECK(!full() && data == original && calls == 4);
}
}

int main() {
    scope();
    const auto original = table(false);
    invalid(original);
    decode(original);
    std::puts("PASS synthetic auto landing: 325 slots, byte preservation, atomic rejection, decode guards and 72 option combinations");
}
