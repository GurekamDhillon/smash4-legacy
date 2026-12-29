// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone, no title or device. From the repository root:
// clang++ -std=c++20 -O2 -Iruntime/ppc tests/os/heap_order.cpp -o heap_order.exe
#include "../../runtime/os/memory.cpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "heap check failed at line %d\n", __LINE__); std::exit(1); } } while (0)

namespace {
constexpr uint32_t heap = 4096, size = 65536, end = heap + size;
std::array<uint8_t, end + 64> ram{};
ppc::Context cpu{};
unsigned reads;
}

namespace ppc {
uint8_t* g_memory = ram.data();
alignas(64) uint8_t g_dirty[PAGE_COUNT];
uint8_t* span(uint32_t at, uint32_t n, bool) {
    CHECK(at >= heap && at <= end && n <= end - at);
    return g_memory + at;
}
uint8_t* region(uint32_t, uint32_t, bool) { std::abort(); }
void call(Context&, uint8_t*, uint32_t) { std::abort(); }
[[noreturn]] void fatal(Context&, const char*, uint32_t) { std::abort(); }
}
namespace os {
uint32_t game_data_end() { std::abort(); }
uint32_t rd32(uint32_t a) {
    ++reads;
    CHECK(a >= heap && a <= end - 4);
    return ppc::ld32(cpu, ram.data(), a);
}
void wr32(uint32_t a, uint32_t v) {
    CHECK(a >= heap && a <= end - 4);
    ppc::st32(cpu, ram.data(), a, v);
}
}

namespace {
using os::rd32;
constexpr uint32_t first = heap + 0x54, header = 20, capacity = end - first - header;

uint32_t alloc(uint32_t n, int alignment = 4) {
    const auto p = os::heap_alloc(cpu, heap, n, alignment);
    const unsigned a = std::abs(alignment);
    CHECK(p >= first + header && p <= end - n && !(p % a));
    return p;
}
void release(uint32_t p) { os::heap_free(cpu, heap, p); }

// Read only the guest's documented heap layout. Verify both directions
// of each list and a gap-free partition of the entire heap, including
// alignment slack that is too small to make another free block.
void check_heap(unsigned free_count, const std::vector<uint32_t>& active) {
    std::vector<std::pair<uint32_t,uint32_t>> ranges;
    std::vector<uint32_t> found;
    uint32_t total = 0;
    for (bool used : {false, true}) {
        const uint32_t list = heap + (used ? 0x48 : 0x40);
        uint32_t prev = 0, last_end = 0, count = 0;
        for (auto b = rd32(list); b; b = rd32(b + 12)) {
            CHECK(++count <= size / (header + 4));
            CHECK(b >= first && b <= end - header && !(b & 3));
            CHECK(rd32(b + 8) == prev);
            CHECK(rd32(b + 16) == (used ? 0x55440000u : 0x46520000u));
            const auto bytes = rd32(b + 4);
            CHECK(bytes >= 4 && !(bytes & 3) && bytes <= end - b - header);
            const auto gap = (rd32(b) >> 8) & 0x7fffff;
            CHECK(gap < header + 4 && (!gap || used));
            if (used) found.push_back(b + header);
            else {
                CHECK(last_end < b); // sorted, with adjoining holes coalesced
                total += bytes;
            }
            prev = b;
            last_end = b + header + bytes;
            ranges.emplace_back(b - gap, last_end);
        }
        CHECK(rd32(list + 4) == prev);
        if (!used) CHECK(count == free_count);
    }
    CHECK(found == active);
    std::sort(ranges.begin(), ranges.end());
    auto cursor = first;
    for (auto [a,b] : ranges) { CHECK(a == cursor); cursor = b; }
    CHECK(cursor == end);
    cpu.r[3] = heap;
    os::MEMGetTotalFreeSizeForExpHeap(cpu, nullptr);
    CHECK(cpu.r[3] == total);
}

void reset() {
    ram.fill(0xa5);
    CHECK(os::heap_create(cpu, heap, size, 1) == heap);
    check_heap(1, {});
}

void choices() {
    reset();
    const auto a = alloc(768), x = alloc(44), b = alloc(512), y = alloc(92), c = alloc(512);
    const auto z = alloc(end - c - 512 - header);
    check_heap(0, {a,x,b,y,c,z});
    CHECK(!os::heap_alloc(cpu, heap, 4, 4));
    release(c); release(a); release(b);
    check_heap(3, {x,y,z});
    const auto snapshot = ram;
    for (bool nearest : {false,true}) for (bool back : {false,true}) {
        ram = snapshot;
        cpu.r[3] = heap;
        cpu.r[4] = nearest;
        os::MEMSetAllocModeForExpHeap(cpu, nullptr);
        const auto p = alloc(224, back ? -4 : 4);
        // Equal-size nearest-fit candidates retain the direction's first tie.
        CHECK(p == (back ? c + 512 - 224 : nearest ? b : a));
        check_heap(3, {x,y,z,p});
        release(p);
        check_heap(3, {x,y,z});
    }
    auto repeat = [&] {
        ram = snapshot;
        cpu.r[3] = heap;
        cpu.r[4] = 1;
        os::MEMSetAllocModeForExpHeap(cpu, nullptr);
        const auto mid = alloc(64, 256);
        CHECK(mid == ((b + 255) & ~255u) && mid > b + header && mid + 64 + header < b + 512);
        check_heap(4, {x,y,z,mid}); // both split remainders, between older holes
        release(mid);
        check_heap(3, {x,y,z});
        release(y);
        check_heap(2, {x,z});
        release(x); release(z);
        check_heap(1, {});
    };
    repeat();
    const auto completed = ram;
    reset();
    alloc(128, -64); // disturb the heap before restoring the earlier frame
    repeat();
    CHECK(ram == completed);
}

void small_gaps() {
    reset();
    const auto p = alloc(5, 16); // 8 bytes of prefix slack, 8 rounded payload bytes
    CHECK(p == first + header + 8 && rd32(p - header + 4) == 8);
    for (unsigned i = 0; i < 8; ++i) CHECK(ram[p + i] == 0);
    check_heap(1, {p});
    release(p);
    const auto exact = alloc(capacity - 20);
    CHECK(exact == first + header && rd32(exact - header + 4) == capacity);
    check_heap(0, {exact});
    release(exact);
    check_heap(1, {});
}

struct Cost { unsigned split, tail_free, both, rejoin; };
Cost fragmented(unsigned holes) {
    reset();
    std::vector<uint32_t> active, free_later;
    for (unsigned i = 0; i < holes; ++i) {
        free_later.push_back(alloc(24));
        active.push_back(alloc(24));
    }
    for (auto it = free_later.rbegin(); it != free_later.rend(); ++it) release(*it);
    check_heap(holes + 1, active);
    // End-first allocation selects the final hole immediately. Neither
    // splitting it nor freeing at the end should walk the earlier holes.
    reads = 0;
    const auto tail = alloc(256, -256);
    const unsigned split = reads;
    CHECK(tail == end - 256);
    active.push_back(tail);
    check_heap(holes + 1, active);
    reads = 0;
    release(tail);
    const unsigned tail_free = reads;
    active.pop_back();
    check_heap(holes + 1, active);
    // Larger alignment than payload leaves a hole on each side. Rejoin
    // the two neighbors when freeing immediately before the last hole.
    reads = 0;
    const auto inner = alloc(64, -256);
    const unsigned both = reads;
    CHECK(inner == end - 256);
    active.push_back(inner);
    check_heap(holes + 2, active);
    reads = 0;
    release(inner);
    const unsigned rejoin = reads;
    active.pop_back();
    check_heap(holes + 1, active);
    for (auto it = active.rbegin(); it != active.rend(); ++it) release(*it);
    check_heap(1, {});
    CHECK(alloc(capacity) == first + header);
    return {split,tail_free,both,rejoin};
}
}

int main() {
    choices();
    small_gaps();
    const auto small = fragmented(8), large = fragmented(384);
    std::printf("8/384 holes: end split %u/%u reads, tail free %u/%u reads, "
                "double split %u/%u reads, rejoin %u/%u reads\n",
                small.split, large.split, small.tail_free, large.tail_free,
                small.both, large.both, small.rejoin, large.rejoin);
    std::fflush(stdout);
    CHECK(large.split <= small.split + 8 && large.tail_free <= small.tail_free + 8);
    CHECK(large.both <= small.both + 8 && large.rejoin <= small.rejoin + 8);
    std::puts("PASS heap selection, alignment, coalescing, restore and bounded tail reads");
}
