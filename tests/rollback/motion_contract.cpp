// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic guest only. This proves input delivery and repeatability.
// The fixture does not have fighters or move states.
#include "../../runtime/driver/script.h"
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace {
void check(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "FAIL motion at tick %llu: %s\n", (unsigned long long)driver::frame(), reason);
        std::exit(1);
    }
}
uint64_t number(std::string_view s, int base) {
    uint64_t n = 0;
    auto result = std::from_chars(s.data(), s.data() + s.size(), n, base);
    check(result.ec == std::errc{} && result.ptr == s.data() + s.size(), "invalid number");
    return n;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 5 || (argc - 3) % 2) return 2;
    const auto frames = number(argv[2], 10);
    check(frames > 0 && frames <= 3600, "frame count");
    check(driver::start(argv[1], {}), "driver start");
    const auto initial = driver::hashes();
    const auto before = driver::pictures();
    driver::capture();
    std::vector<driver::Hashes> straight(frames);
    for (int arg = 3; arg < argc; arg += 2) {
        driver::Script script;
        std::string error;
        if (!script.read(argv[arg], error)) check(false, error.c_str());
        check(script.id == number(argv[arg + 1], 16), "script id");
        check(script.changes.size() >= 3 && script.changes.back().frame < frames, "script range");
        for (unsigned pass = 0; pass < 2; ++pass) {
            bool active = false;
            for (uint64_t f = 0; f < frames; ++f) {
                auto pads = script.at(f);
                check(pads.player[0].kind == os::PadKind::GameCube && pads.player[1].kind == os::PadKind::Pro,
                      "controller type");
                for (auto p : pads.player)
                    active |= p.buttons || p.left_x || p.left_y || p.right_x || p.right_y ||
                              p.left_trigger || p.right_trigger;
                check(driver::step(pads) == driver::Step::Done && driver::frame() == f + 1 &&
                      driver::pictures() == before + f + 1, "incomplete fixture step");
                if (!pass) straight[f] = driver::hashes();
                else check(straight[f] == driver::hashes(), "divergent replay");
            }
            check(active && driver::restore(0) && driver::frame() == 0 &&
                  driver::pictures() == before && driver::hashes() == initial, "restart");
        }
    }
    std::printf("PASS synthetic %d scripts, %llu ticks per script, two matching passes each\n",
                (argc - 3) / 2, (unsigned long long)frames);
}
