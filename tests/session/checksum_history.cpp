// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../net/checksum_history.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <string_view>

namespace {
struct Reference {
    std::map<int32_t, uint32_t> values;
    void clear() { values.clear(); }
    const uint32_t* find(int32_t frame) const {
        auto it = values.find(frame);
        return it == values.end() ? nullptr : &it->second;
    }
    bool record(int32_t frame, uint32_t value, bool replace = false) {
        if (replace) values[frame] = value;
        else {
            auto [it, inserted] = values.emplace(frame, value);
            if (!inserted && it->second != value) return false;
        }
        if (values.size() > 600) values.erase(values.begin());
        return true;
    }
};
void require(bool ok) {
    if (!ok) { std::fputs("checksum history mismatch\n", stderr); std::exit(1); }
}
void compare() {
    mu_net::ChecksumHistory actual;
    Reference ref;
    std::mt19937 rng(129);
    auto lookup = [&](int frame) {
        auto a = actual.find(frame), b = ref.find(frame);
        require(a && b ? *a == *b : a == b);
    };
    for (int game = 0; game < 3; ++game) {
        actual.clear();
        ref.clear();
        lookup(10000);
        for (int i = 1; i <= 10000; ++i) {
            const int f = game == 2 ? 1 + int(rng() % 1800) : i * (game + 1);
            const uint32_t value = rng();
            for (bool replace : {false, false, true}) {
                auto check = replace ? value + 2 : value;
                require(actual.record(f, check, replace) == ref.record(f, check, replace));
                require(actual.record(f, check + 1) == ref.record(f, check + 1));
                lookup(f);
            }
            lookup(f - 7);
            lookup(f - 599 * (game + 1));
            lookup(f - 600 * (game + 1));
            lookup(int(rng() % 1800));
        }
        for (int i = 0; i <= 20001; ++i) lookup(i);
    }
}
template<class History> double bench(uint64_t& sum) {
    History h;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 1; i <= 100000; ++i) {
        h.record(i, i + 1);
        if (const auto* p = h.find(i - 7)) sum += *p;
    }
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / 100000;
}
}
int main(int argc, char** argv) {
    compare();
    std::puts("PASS checksum history agrees with map across wrap, gaps, conflicts, revisions and rematches");
    if (argc == 2 && std::string_view(argv[1]) == "--bench") {
        std::array<double, 7> old{}, now{};
        uint64_t a = 0, b = 0;
        for (unsigned i = 0; i < old.size(); ++i) {
            old[i] = bench<Reference>(a);
            now[i] = bench<mu_net::ChecksumHistory>(b);
        }
        require(a && a == b);
        std::sort(old.begin(), old.end());
        std::sort(now.begin(), now.end());
        std::printf("Median ns per insertion + seven-back lookup: map %.1f, ring %.1f\n", old[3], now[3]);
    }
}
