// SPDX-License-Identifier: GPL-3.0-or-later
// Two separate processes run this with and without a discarded constructor.
// Only valid on the driver fixture. No network traffic, no guest data files.
#include "../../runtime/driver/driver.h"
#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    if (argc != 3 || (std::strcmp(argv[2], "clean") && std::strcmp(argv[2], "discard"))) return 2;
    if (!driver::start(argv[1], {})) return 1;
    const auto initial = driver::hashes();
    driver::capture();
    if (!std::strcmp(argv[2], "discard")) {
        const auto make = os::function("nn_boss", "__ct__Q3_2nn4boss4TaskFv");
        if (!make) return 2;
        ppc::Context context{};
        context.r[3] = 0x10040000; // unused scratch beyond fixture data
        make(context, ppc::g_memory);
        if (driver::hashes().memory == initial.memory) return 1;
    }
    if (!driver::restore(0) || driver::hashes() != initial) return 1;
    driver::Pads pads{};
    pads.player[0].kind = os::PadKind::GameCube;
    pads.player[1].kind = os::PadKind::Pro;
    for (int i = 0; i < 24; ++i) {
        if (driver::step(pads) != driver::Step::Done) return 1;
        auto h = driver::hashes();
        std::printf("%d %016llX %016llX %016llX %016llX\n", i, (unsigned long long)h.memory,
                    (unsigned long long)h.threads, (unsigned long long)h.drawn, (unsigned long long)h.heard);
    }
    return 0;
}
