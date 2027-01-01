// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone, no title or device. From the repository root:
// clang++ -std=c++20 -O2 -Iruntime/ppc tests/os/heap_order.cpp -o heap_order.exe
// Run with S4_HEAP_INDEX=1 to check indexed selection and restore.
// Repeat with -DS4_LOCAL_HEAP_TAIL to test bounded reverse insertion.
#define S4_TEST_HEAP_READS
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
unsigned reads, scan_reads;
uint32_t expected_fallback;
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
void count_heap_scan(uint32_t a) {
    CHECK(a >= heap && a <= end - 4);
    ++reads;
    ++scan_reads;
}
uint32_t rd32(uint32_t a) {
    ++reads;
    if (expected_fallback) {
        CHECK(a == expected_fallback);
        expected_fallback = 0;
        return 0x12345678;
    }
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
    auto* index = os::free_blocks(heap);
    if (index) CHECK(index->holes.size() == free_count);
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
                if (index) {
                    CHECK(index->holes[count - 1].at == b);
                    CHECK(index->holes[count - 1].room == bytes);
                }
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

// Narrow the middle free extent from alternating ends. Neither
// neighboring hole is large enough, including for reverse first fit.
void single_remainders() {
    reset();
    const auto low = alloc(8), left = alloc(16), mid = alloc(256), right = alloc(16);
    constexpr auto used = 8 + 16 + 256 + 16 + 4 * header;
    const auto tail = alloc(capacity - used - header - 8);
    release(low);
    release(mid);
    check_heap(3, {left, right, tail});
    const auto front = alloc(32);
    CHECK(front == mid);
    check_heap(3, {left, right, tail, front});
    const auto back = alloc(32, -4);
    CHECK(back == mid + 256 - 32);
    check_heap(3, {left, right, tail, front, back});
    release(front);
    release(back);
    check_heap(3, {left, right, tail});
    release(left);
    release(right);
    release(tail);
    check_heap(1, {});
}

void scan_coverage() {
    // Big-endian and unaligned loads. A word crossing RAM's end or in a
    // translated region must use the normal rd32 path with the exact address.
    ram[heap + 1] = 0x01; ram[heap + 2] = 0x23;
    ram[heap + 3] = 0x45; ram[heap + 4] = 0x67;
    CHECK(os::scan_word(heap + 1) == 0x01234567);
    for (auto at : {ppc::RAM_SIZE - 3, ppc::RAM_SIZE - 2, ppc::RAM_SIZE - 1,
                    ppc::RAM_SIZE, ppc::MEM1_BASE, ppc::BUCKET_BASE, ppc::LC_BASE, ~0u}) {
        expected_fallback = at;
        CHECK(os::scan_word(at) == 0x12345678 && !expected_fallback);
    }
    reset();
    std::vector<uint32_t> holes;
    for (unsigned i = 0; i < 384; ++i) {
        holes.push_back(alloc(24));
        alloc(24);
    }
    for (auto it = holes.rbegin(); it != holes.rend(); ++it) release(*it);
    const auto saved = ram;
    const bool indexed = os::free_blocks(heap) != nullptr;
    for (int align : {4, -4}) {
        ++state::memory_epoch;
        std::memset(ppc::g_dirty, 0, sizeof ppc::g_dirty);
        scan_reads = 0;
        CHECK(!os::heap_alloc(cpu, heap, capacity, align));
        CHECK(scan_reads == (indexed ? 0u : 2u * (holes.size() + 1)));
        CHECK(ram == saved);
        CHECK(std::none_of(ppc::g_dirty, ppc::g_dirty + ppc::PAGE_COUNT, [](auto x) { return x; }));
    }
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
        ++state::memory_epoch;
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
        ++state::memory_epoch;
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

// Free-list lengths straddle two eight-entry groups. Only one hole is
// large enough, including when it falls in the final partial group.
void grouped_search() {
    for (unsigned count : {7u, 8u, 9u, 16u, 19u}) {
        for (unsigned fit = 0; fit < count; ++fit) {
            reset();
            std::vector<uint32_t> holes, live;
            for (unsigned j = 0; j < count; ++j) {
                holes.push_back(alloc(j == fit ? 256 : 24));
                live.push_back(alloc(24));
            }
            live.push_back(alloc(end - live.back() - 24 - header));
            for (auto addr : holes) release(addr);
            check_heap(count, live);
            for (bool nearest : {false, true}) for (int align : {4, -4}) {
                cpu.r[3] = heap;
                cpu.r[4] = nearest;
                os::MEMSetAllocModeForExpHeap(cpu, nullptr);
                CHECK(!os::heap_alloc(cpu, heap, 260, align));
                const auto chosen = alloc(256, align);
                CHECK(chosen == holes[fit]);
                release(chosen);
                check_heap(count, live);
            }
        }
    }
}

// Exercise both search directions and the meeting point. Equal-sized
// blocks make the expected free runs independent of the allocator.
void shuffled_frees() {
    constexpr unsigned count = 257;
    reset();
    std::vector<uint32_t> active;
    std::array<unsigned, count> order{};
    std::array<bool, count + 1> free{};
    free[count] = true; // unused tail
    uint32_t seed = 17;
    for (unsigned i = 0; i < count; ++i) {
        active.push_back(alloc(80));
        order[i] = i;
        seed = seed * 1664525u + 1013904223u;
        std::swap(order[i], order[seed % (i + 1)]);
    }
    const auto addresses = active;
    for (unsigned i : order) {
        release(addresses[i]);
        active.erase(std::find(active.begin(), active.end(), addresses[i]));
        free[i] = true;
        unsigned runs = 0;
        for (unsigned n = 0; n <= count; ++n)
            runs += free[n] && (!n || !free[n - 1]);
        check_heap(runs, active);
    }
    CHECK(alloc(capacity) == first + header);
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

// The returned allocation has a live right neighbor before the final
// free extent. Test both a new free-list node and a merge on the left.
struct TailReads { unsigned warm, restored; };
TailReads separated_tail(unsigned holes, bool merge_left) {
    reset();
    std::vector<uint32_t> active, release_later;
    for (unsigned i = 0; i < holes; ++i) {
        release_later.push_back(alloc(24));
        active.push_back(alloc(24));
    }
    if (merge_left) release_later.push_back(alloc(24));
    const auto middle = alloc(32);
    const auto right = alloc(40);
    active.push_back(right);
    for (auto it = release_later.rbegin(); it != release_later.rend(); ++it) release(*it);
    const auto saved = ram;
    reads = 0;
    release(middle);
    const unsigned cost = reads;
    check_heap(holes + 2, active);
    const auto expected = ram;
    release(right);
    ram = saved;
    ++state::memory_epoch;
    reads = 0;
    release(middle);
    const unsigned restored = reads;
    CHECK(ram == expected);
    // First touch after restore rebuilds the optional host index from
    // H_FREE and the size and next pointer of every hole, including the tail.
    const unsigned rebuild = os::free_blocks(heap) ? 1 + 2 * (release_later.size() + 1) : 0;
    CHECK(restored == cost + rebuild);
    release(right);
    active.pop_back();
    check_heap(holes + 1, active);
    return {cost, restored};
}

// The middle block is physically near the tail but many tiny, high
// holes separate them. A wrong distance hint must not walk that suffix.
unsigned clustered_tail(unsigned holes) {
    reset();
    const auto first_free = alloc(24);
    const auto spacer = alloc(40000);
    const auto middle = alloc(32);
    const auto right = alloc(40);
    std::vector<uint32_t> active{spacer, right}, later;
    for (unsigned i = 0; i < holes; ++i) {
        later.push_back(alloc(24));
        active.push_back(alloc(24));
    }
    release(first_free);
    for (auto it = later.rbegin(); it != later.rend(); ++it) release(*it);
    reads = 0;
    release(middle);
    const auto cost = reads;
    check_heap(holes + 3, active);
    return cost;
}

// Keep three free blocks above the insertion, including the final
// extent. A long prefix should not increase the warm traversal cost.
unsigned high_gap(unsigned prefix) {
    reset();
    std::vector<uint32_t> active, later;
    for (unsigned i = 0; i < prefix; ++i) {
        later.push_back(alloc(24));
        active.push_back(alloc(24));
    }
    const auto middle = alloc(32);
    for (unsigned i = 0; i < 2; ++i) {
        active.push_back(alloc(24));
        later.push_back(alloc(24));
    }
    active.push_back(alloc(24));
    for (auto it = later.rbegin(); it != later.rend(); ++it) release(*it);
    reads = 0;
    release(middle);
    const auto cost = reads;
    check_heap(prefix + 4, active);
    return cost;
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
    scan_coverage();
    single_remainders();
    choices();
    grouped_search();
    shuffled_frees();
    small_gaps();
    for (bool merge_left : {false, true}) {
        const auto small = separated_tail(8, merge_left);
        const auto large = separated_tail(384, merge_left);
        std::printf("8/384 holes: separated tail (%s) %u/%u warm, %u/%u post-restore reads\n",
                    merge_left ? "coalesce" : "insert", small.warm, large.warm,
                    small.restored, large.restored);
        std::fflush(stdout);
        CHECK(large.warm <= small.warm + 2);
        if (!os::free_blocks(heap)) CHECK(large.restored <= small.restored + 2);
    }
    const auto near = clustered_tail(15), miss = clustered_tail(16), far = clustered_tail(256);
    std::printf("clustered tail: 15/16/256 intervening holes %u/%u/%u reads\n", near, miss, far);
    CHECK(miss <= near + 2 && far == miss && far <= 32);
    const auto short_prefix = high_gap(8), long_prefix = high_gap(384);
    std::printf("high gap: 8/384 earlier holes %u/%u reads\n", short_prefix, long_prefix);
    // The default forward scan is the comparison baseline. The bounded
    // tail probe and the warm index should avoid the full prefix.
#ifdef S4_LOCAL_HEAP_TAIL
    constexpr bool tail_probe = true;
#else
    constexpr bool tail_probe = false;
#endif
    if (tail_probe || os::free_blocks(heap))
        CHECK(long_prefix <= short_prefix + 2 && long_prefix <= 32);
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
