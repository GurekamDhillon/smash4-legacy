// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone. Do not link the real driver or a graphics backend.
// clang++ -std=c++20 -Iruntime/ppc tests/session/graphics_restore.cpp -o graphics_restore
#include "../../host/graphics_restore.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::exit(1); } } while (0)

namespace {
struct Scan {
    struct Range {
        uint32_t at, bytes;
        bool operator==(const Range&) const = default;
    };
    uint64_t stale = 0;
    uint64_t carried() const { return stale; }
};
struct Mock {
    uint64_t current = 0;
    int captures = 0, restores = 0;
    bool busy = false, fail = false, wrong = false;
    std::array<Scan::Range,3> changed{};
    size_t count = 0;
} guest;

struct Bridge {
    struct Moment { uint64_t frame; int marker; };
    Scan screen;
    int marker = 0, full = 0, partial = 0;
    bool broken = false, throws = false;
    size_t count = 0;
    std::array<Scan::Range,3> received{};
    const Scan& scan() const { return screen; }
    const char* stream_error() const { return broken ? "failure" : nullptr; }
    const char* render_error() const { return nullptr; }
    Moment moment() { return {guest.current,marker}; }
    void apply(const Moment& m) {
        CHECK(!guest.busy && m.frame == guest.current);
        if (throws) throw 1;
        marker = m.marker;
    }
    void back_to(const Moment& m) { apply(m); ++full; }
    void back_to(const Moment& m, const Scan::Range* ranges, size_t n) {
        apply(m);
        ++partial;
        count = n;
        CHECK(n <= received.size());
        for (size_t i = 0; i < n; ++i) received[i] = ranges[i];
    }
};
}

namespace driver {
uint64_t frame() { CHECK(!guest.busy); return guest.current; }
void capture() { CHECK(!guest.busy); ++guest.captures; }
bool restore(uint64_t target, RestoredRange emit, void* user) {
    CHECK(!guest.busy && emit);
    guest.busy = true;
    ++guest.restores;
    for (size_t i = 0; i < guest.count; ++i)
        emit(user, guest.changed[i].at, guest.changed[i].bytes);
    if (!guest.fail) guest.current = target + guest.wrong;
    guest.busy = false;
    return !guest.fail;
}
}

int main() {
    {
        Bridge b;
        host::GraphicsRestore<Bridge,2> pair(b);
        guest.current = 3000;
        CHECK(!pair.restore(3000) && !pair.capture(1) && !guest.captures);
        for (int n = 0; n < driver::MOST_CAPTURES+1; ++n) {
            guest.current = 3000+n;
            b.marker = n;
            CHECK(pair.capture(guest.current));
        }
        const uint64_t last = guest.current;
        b.marker = 999;
        CHECK(pair.capture(last)); // replacing a frame must not evict another
        CHECK(!pair.restore(3000) && !pair.restore(last+1) && !guest.restores);
        guest.current++;
        guest.changed[0] = {ppc::MEM1_BASE,8192};
        guest.changed[1] = {ppc::BUCKET_BASE,4096};
        guest.count = 2;
        b.marker = -1;
        CHECK(pair.restore(last) && b.marker == 999 && b.count == 2 && !b.full);
        CHECK(b.received[0] == guest.changed[0] && b.received[1] == guest.changed[1]);
        CHECK(!pair.needs_redraw());
        ++b.screen.stale;
        CHECK(pair.needs_redraw());
        guest.changed[2] = {ppc::LC_BASE,4096};
        guest.count = 3;
        CHECK(pair.restore(last-1) && b.full == 1 && b.partial == 1 && !pair.needs_redraw());
        guest.current = last+1;
        CHECK(!pair.restore(last)); // discarded branch, even after advancing again
        guest.count = 0;
        CHECK(pair.restore(3001) && b.marker == 1 && !b.count && b.partial == 2);
        guest.changed[0] = {0xfffff000u,8192};
        guest.count = 1;
        CHECK(pair.restore(3001) && b.full == 2);
        guest.current = 0; // a reset outside the owner must fail closed
        CHECK(!pair.restore(3001) && !pair.capture(0));
    }
    for (int fault : {0,1,2,3}) {
        guest = {};
        Bridge b;
        host::GraphicsRestore pair(b);
        CHECK(pair.capture(0));
        guest.current = 1;
        guest.changed[0] = {4096,4096};
        guest.count = 1;
        guest.fail = fault == 0;
        guest.wrong = fault == 1;
        b.throws = fault == 2;
        b.broken = fault == 3;
        CHECK(!pair.restore(0) && pair.needs_redraw());
        CHECK(!b.partial && !b.full && !pair.capture(guest.current));
        CHECK(!pair.restore(0) && guest.restores == (fault == 3 ? 0 : 1));
    }
    std::puts("PASS graphics restore pairing, eviction, replacement, stale branch, guest spans, overflow, carried and failures");
}
