// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone tests of the capture/restore contract. Use the driver fixture.
#include "../../runtime/driver/driver.h"
#include "../../runtime/state/save.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace driver;
void require(bool test, const char* name) {
    if (!test) {
        std::fprintf(stderr, "FAIL at frame %llu: %s\n", (unsigned long long)frame(), name);
        std::exit(1);
    }
}
void advance() {
    Pads p{};
    const auto f = frame();
    p.player[0] = {os::PadKind::GameCube, 0, f % 3 == 0 ? -0.75f : 0.5f};
    p.player[1] = {os::PadKind::Pro, 0, f % 2 == 0 ? -0.5f : 0.25f};
    require(step(p) == Step::Done && frame() == f + 1, "step");
}
void checkpoints(const char* image) {
    constexpr auto limit = MOST_CAPTURES;
    require(start(image, {}), "boot");
    // Both sides of a 64-flag group and the last word in each of the three
    // small memories. Hashing must not clear dirty flags before capture.
    constexpr uint32_t probes[] = {0x1003fffc, 0x10040000, 0xffc07ffc, 0xffc47ffc, 0xffc87ffc};
    for (auto address : probes) {
        const auto before = hashes();
        os::wr32(address, os::rd32(address) ^ 0x13579bdf);
        const auto after = hashes();
        require(after.memory != before.memory, "dirty page missing from hash");
        capture();
        require(hashes() == after, "capture changed hash");
        os::wr32(address, os::rd32(address) ^ 0x2468ace0);
        require(restore(0) && hashes() == after, "dirty page boundary restore");
    }
    require(start(image, {}), "restart after boundary probes");
    // Two fixture-only scratch pages. Overwrite one twice, then dirty a
    // different page only on replacement. Both need the original undo data.
    constexpr uint32_t a = 0x10040000, b = 0x10042000;
    os::wr32(a, 11);
    os::wr32(b, 22);
    capture();
    advance();
    os::wr32(a, 33);
    capture();
    os::wr32(a, 44);
    os::wr32(b, 55);
    capture();
    require(state::stats.pages_saved == 2, "replacement dirty count");
    capture();
    require(state::stats.pages_saved == 0, "clean replacement copied an old delta");
    os::wr32(b, 77);
    capture();
    require(state::stats.pages_saved == 1 && !ppc::g_dirty[b >> ppc::PAGE_SHIFT],
            "replacement failed to consume one dirty page");
    os::wr32(a, 66);
    os::wr32(b, 88);
    require(restore(1) && os::rd32(a) == 44 && os::rd32(b) == 77, "replacement lost new values");
    require(restore(0) && os::rd32(a) == 11 && os::rd32(b) == 22, "replacement damaged predecessor");
    for (int i = 0; i < 20; ++i) advance();
    const auto first = frame();
    Hashes expected[limit + 1];
    uint32_t shown[limit + 1];
    for (int i = 0; i <= limit; ++i) {
        expected[i] = hashes();
        shown[i] = pictures();
        capture();
        advance();
    }
    const auto current = hashes();
    require(!restore(first) && !restore(frame() + 1) && current == hashes(), "eviction or failed load changed state");
    require(restore(first + limit - 2), "restore historical checkpoint");
    require(!restore(first + limit), "future survived a rewind");
    for (int i = limit - 2; i <= limit; ++i) {
        require(hashes() == expected[i] && pictures() == shown[i], "audio, video or state changed after reload");
        if (i != limit - 2) capture();
        advance();
    }
    require(current == hashes(), "replaying tail did not recover the original state");
    require(restore(first + limit), "new tail missing");
    for (int i = 0; i < limit * 2; ++i) capture();
    require(restore(first + 1), "recapturing one frame evicted a distinct checkpoint");
    require(frame() == first + 1 && pictures() == shown[1] && hashes() == expected[1], "oldest surviving state damaged");
    require(!restore(first + 2), "newer branch still reachable");
    std::puts("PASS: 16 distinct checkpoints, replacement, eviction, branch truncation, cross-channel restore");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    checkpoints(argv[1]);
}
