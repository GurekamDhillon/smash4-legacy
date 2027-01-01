// SPDX-License-Identifier: GPL-2.0-or-later
// Appended to the synthetic scalar and optimized units by test_adjacent_psq.py.
#include <array>
#include <cassert>
#include <cstdio>
#include "mem1_writes.h"

namespace {
constexpr uint32_t page = 1u << ppc::PAGE_SHIFT;
constexpr uint32_t mapped_page = ppc::RAM_SIZE >> ppc::PAGE_SHIFT;
struct Result {
  std::array<uint8_t, 4 * page> main;
  std::array<uint8_t, 16> mapped;
  std::array<uint8_t, 5> dirty;
  std::array<uint32_t, 4> addresses, widths;
  unsigned calls, fault, polls;
  uint64_t mem1_writes;
  bool failed;
  bool operator==(const Result&) const = default;
};
Result result;
uint32_t limit;
}  // namespace

namespace ppc {
// A short mapping exposes partial writes, including a fault on lane four.
uint8_t* region(uint32_t ea, uint32_t len, bool write) {
  assert(write && result.calls < 4);
  result.addresses[result.calls] = ea;
  result.widths[result.calls++] = len;
  const uint32_t at = ea - MEM1_BASE;
  if (at >= limit || len > limit - at) return nullptr;
  g_dirty[mapped_page] = 1;
  note_backing_write(mapped_page);
  return result.mapped.data() + at;
}
void loop_poll(Context& c) {
  ++result.polls;
  assert(result.polls == 1 && c.backedges == 1024 && c.ctr == 1);
  assert(g_dirty[1] == 1 && g_dirty[2] == 1 && !result.calls);
  // The second iteration must fetch a fresh EA and GQR after the poll.
  c.r[9] = MEM1_BASE + 4;
  c.gqr[0] = 7;
}
[[noreturn]] void fatal(Context&, const char*, uint32_t value) { throw value; }
}  // namespace ppc

namespace {
using namespace ppc;

Result run(Fn fn, uint32_t low, uint32_t q, uint64_t bits0, uint8_t mark, bool loop = false) {
  result = {};
  result.main.fill(0xa5);
  result.mapped.fill(0x5a);
  g_dirty[0] = g_dirty[3] = 1;
  g_dirty[1] = g_dirty[2] = g_dirty[mapped_page] = mark;
  mem1_writes[0] = 0;
  Context c{};
  c.r[0] = 0x2000;
  c.r[9] = low + 4u;
  c.f[3].u0 = bits0;
  c.f[3].u1 = ~bits0;
  c.f[31].u0 = 0x4008000000000000ull;
  c.f[31].u1 = 0xc01c000000000000ull;
  c.gqr[0] = q;
  c.backedges = 1023;
  c.ctr = 2;
  c.reserve = 1;
  c.reserve_addr = low;
  unsigned char before[sizeof(Context)];
  std::memcpy(before, &c, sizeof c);
  try {
    fn(c, result.main.data());
  } catch (uint32_t fault) {
    result.failed = true;
    result.fault = fault;
  }
  if (loop) {
    assert(result.polls == 1 && !c.ctr && c.backedges == 1024);
    assert(c.r[9] == MEM1_BASE + 4 && c.gqr[0] == 7);
  } else {
    assert(!std::memcmp(before, &c, sizeof c));
  }
  result.mem1_writes = mem1_writes[0];
  result.dirty = {g_dirty[0], g_dirty[1], g_dirty[2], g_dirty[3], g_dirty[mapped_page]};
  return result;
}

unsigned cases;
void compare(Fn scalar, Fn fused, uint32_t low, uint32_t q, uint64_t bits0, uint8_t mark) {
  const auto expected = run(scalar, low, q, bits0, mark);
  adjacent_psq_counts = {};
  const auto actual = run(fused, low, q, bits0, mark);
  const bool fast = (q & 7u) == 0 && low <= RAM_SIZE-16u;
  assert(adjacent_psq_counts.fast == fast && adjacent_psq_counts.fallback == !fast);
  assert(actual == expected);
  assert(actual.mem1_writes == actual.calls - unsigned(actual.failed && actual.calls));
  if (fast) {
    assert(!actual.failed && !actual.calls);
    for (unsigned p = 1; p <= 2; ++p)
      assert(actual.dirty[p] == (low/page <= p && p <= (low+15)/page ? 1 : mark));
  }
  ++cases;
}
}  // namespace

int main() {
  using namespace ppc;
  // Both ends of the signed-zero and tiny range, both NaN classes and
  // infinities. Preserve the original integer encoding and byte order.
  for (uint64_t x : {0ull, 0x8000000000000000ull, 1ull, 0x380fffffffffffffull,
                     0x3810000000000000ull, 0x3ff0000000000000ull, 0x7ff0000000000000ull,
                     0x7ff0000040000000ull, 0xfff8123456789abcull}) {
    for (uint8_t mark : {0, 4}) {
      for (uint32_t low = 2*page-16; low <= 2*page+1; ++low) {
        compare(scalar_up, fused_up, low, 0, x, mark);
        compare(scalar_down, fused_down, low, 0xfffffff8u, x, mark);
        compare(scalar_same, fused_same, low, 0, x, mark);
      }
      compare(scalar_zero, fused_zero, 1, 0, x, mark);
    }
  }

  // Alternate GQR values at the same generated sites. Exercise illegal
  // types, ignored scale, signed and unsigned quantization, and remapping.
  for (uint32_t q : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 0x3f07u, 0x2006u, 0x3f00u}) {
    constexpr uint64_t data = 0xc012000000000000ull;
    compare(scalar_up, fused_up, 2*page-3, q, data, 4);
    compare(scalar_down, fused_down, 2*page-3, q, data, 4);
    for (limit = 0; limit <= 16; ++limit) {
      compare(scalar_up, fused_up, MEM1_BASE, q, data, 4);
      if ((q & 7) == 0) {
        assert(result.failed == (limit < 16));
        assert(result.calls == (limit < 16 ? limit/4+1 : 4));
        if (result.failed) assert(result.fault == MEM1_BASE + 4*(limit/4));
      }
      compare(scalar_down, fused_down, MEM1_BASE, q, data, 4);
    }
  }
  // Descending order commits the wrapped RAM store before the invalid one.
  limit = 0;
  for (uint32_t low : {0xfffffff8u, 0xfffffffcu}) {
    compare(scalar_up, fused_up, low, 0, 0, 4);
    assert(result.failed && result.fault == low && result.main[low+8u] == 0xa5);
    compare(scalar_down, fused_down, low, 0, 0, 4);
    assert(result.failed && result.fault == low && result.main[low+8u] == 0);
  }
  compare(scalar_up, fused_up, RAM_SIZE, 0, 0, 4);
  assert(result.failed && result.fault == RAM_SIZE);
  limit = 16;
  const auto baseline = run(scalar_loop, 2*page-4, 0, 0, 4, true);
  adjacent_psq_counts = {};
  const auto combined = run(fused_loop, 2*page-4, 0, 0, 4, true);
  assert(combined == baseline && !combined.failed && combined.mem1_writes == 4);
  assert(adjacent_psq_counts.fast == 1 && adjacent_psq_counts.fallback == 1);
  ++cases;
  std::printf("PASS %u adjacent paired-store comparisons\n", cases);
}
