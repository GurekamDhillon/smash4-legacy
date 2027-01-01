// SPDX-License-Identifier: GPL-2.0-or-later
// Appended to generated synthetic instructions by test_adjacent_psq.py.
#include <array>
#include <cassert>
#include <cstdio>
#include "mem1_writes.h"

namespace {
using namespace ppc;
constexpr unsigned page = 1u << PAGE_SHIFT;
constexpr unsigned mapped_page = RAM_SIZE >> PAGE_SHIFT;
struct Result {
  std::array<uint8_t, sizeof(Context)> cpu;
  std::array<uint32_t, 4> addresses, widths;
  unsigned calls, polls, fault;
  bool failed;
  bool operator==(const Result&) const = default;
};
using Words = std::array<uint32_t, 4>;
std::array<uint8_t, 16> mapped;
Result result;
uint32_t limit;
}  // namespace

namespace ppc {
uint8_t* region(uint32_t ea, uint32_t len, bool write) {
  assert(!write && result.calls < 4);
  result.addresses[result.calls] = ea;
  result.widths[result.calls++] = len;
  const uint32_t at = ea - MEM1_BASE;
  return at < limit && len <= limit-at ? mapped.data()+at : nullptr;
}
[[noreturn]] void fatal(Context&, const char*, uint32_t value) { throw value; }
void loop_poll(Context& c) {
  ++result.polls;
  assert(result.polls == 1 && c.backedges == 1024 && c.ctr == 1 && !result.calls);
  c.r[9] = MEM1_BASE + 4;
  c.gqr[0] = 7u << 16;
}
}  // namespace ppc

namespace {
Result run(Fn fn, uint32_t low, uint32_t q, Words words, bool loop = false) {
  result = {};
  std::array<uint8_t, 3*page> ram{};
  // The wrap tests touch the small RAM prefix and a faulting high address.
  // Never construct an out-of-object pointer at the guest address.
  const uint32_t start = low < page*2+16 ? low : 0;
  for (unsigned i = 0; i < words.size(); ++i) {
    const uint32_t v = swapped(words[i]);
    std::memcpy(ram.data()+start+4*i, &v, 4);
    std::memcpy(mapped.data()+4*i, &v, 4);
  }
  const auto original = ram;
  const auto original_mapping = mapped;
  g_dirty[0] = 0;
  g_dirty[1] = 4;
  g_dirty[2] = 1;
  g_dirty[mapped_page] = 4;
  mem1_writes[0] = 17;
  Context c;
  std::memset(&c, 0, sizeof c);
  c.r[0] = 0x1000;
  c.r[9] = low + 4;
  c.gqr[0] = q;
  c.f[3].u0 = 11; c.f[3].u1 = 12;
  c.f[31].u0 = 13; c.f[31].u1 = 14;
  c.backedges = 1023;
  c.ctr = 2;
  try {
    fn(c, ram.data());
  } catch (uint32_t fault) {
    result.failed = true;
    result.fault = fault;
  }
  assert(original == ram && original_mapping == mapped);
  assert(!g_dirty[0] && g_dirty[1] == 4 && g_dirty[2] == 1 && g_dirty[mapped_page] == 4);
  assert(mem1_writes[0] == 17);
  assert(loop ? (result.polls == 1 && c.backedges == 1024 && !c.ctr) :
                (!result.polls && c.backedges == 1023 && c.ctr == 2));
  std::memcpy(result.cpu.data(), &c, sizeof c);
  return result;
}

unsigned cases;
void compare(Fn scalar, Fn fused, uint32_t low, uint32_t q, Words words) {
  const auto before = run(scalar, low, q, words);
  adjacent_psq_load_counts = {};
  const auto after = run(fused, low, q, words);
  const bool fast = !(q & 0x70000u) && low <= RAM_SIZE-16u;
  assert(adjacent_psq_load_counts.fast == fast && adjacent_psq_load_counts.fallback == !fast);
  assert(!adjacent_psq_counts.fast && !adjacent_psq_counts.fallback);
  assert(before == after);
  ++cases;
}

// Replay a seven-pair synthetic sequence from the identical saved CPU and
// memory. Change the input data and quantization between calls. No guest
// state, cached pointers or diagnostic counters should affect a replay.
auto sequence(Fn fn, bool alternate) {
  std::array<std::array<uint64_t, 4>, 7> out{};
  std::array<uint8_t, 32> ram{};
  Context c{};
  c.r[9] = 4;
  for (unsigned i = 0; i < out.size(); ++i) {
    c.gqr[0] = i%2 ? (4u << 16) : 7u;
    ram[0] = uint8_t(i + (alternate ? 17 : 9));
    ram[11] = uint8_t(61+i);
    fn(c, ram.data());
    out[i] = {c.f[3].u0, c.f[3].u1, c.f[31].u0, c.f[31].u1};
  }
  return out;
}
}  // namespace

int main() {
  using namespace ppc;
  constexpr Words special{0x7f800001, 0xffc12345, 0x80000000, 1};
  constexpr Words ordinary{0x3f800000, 0xc0a00000, 0x40000000, 0xc0800000};
  for (Words words : {special, ordinary, Words{0, 0x807fffff, 0x7f800000, 0xff800000},
                      Words{0x00800000, 0x7f7fffff, 0xff800001, 0x7fc12345}}) {
    for (uint32_t low = page-16; low <= page+1; ++low) {
      compare(scalar_up, fused_up, low, 0, words);
      compare(scalar_down, fused_down, low, 0x3f000007, words);
      compare(scalar_same, fused_same, low, 0, words);
    }
    compare(scalar_zero, fused_zero, 1, 0, words);
  }
  for (uint32_t q : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 0x3f07u, 0x2006u, 0x3f00u}) {
    compare(scalar_up, fused_up, page-1, q<<16, ordinary);
    for (limit = 0; limit <= 16; ++limit) {
      compare(scalar_up, fused_up, MEM1_BASE, q<<16, ordinary);
      compare(scalar_down, fused_down, MEM1_BASE, q<<16, ordinary);
      compare(scalar_same, fused_same, MEM1_BASE, q<<16, ordinary);
      if (q == 0) {
        Context c;
        std::memcpy(&c, result.cpu.data(), sizeof c);
        assert(result.failed == (limit < 16));
        if (limit < 16) assert(result.fault == MEM1_BASE + 4*(limit/4));
        // The second destination aliases the first. A fault on either
        // lane preserves the last complete pair, never a partial update.
        if (limit < 8) assert(c.f[3].u0 == 11 && c.f[3].u1 == 12);
        else if (limit < 16) assert(c.f[3].ps0 == 1.0 && c.f[3].ps1 == -5.0);
        else assert(c.f[3].ps0 == 2.0 && c.f[3].ps1 == -4.0);
      }
    }
  }
  limit = 0;
  for (uint32_t low : {RAM_SIZE, 0xfffffff8u, 0xfffffffcu}) {
    compare(scalar_up, fused_up, low, 0, ordinary);
    compare(scalar_down, fused_down, low, 0, ordinary);
  }
  limit = 16;
  const auto baseline = run(scalar_loop, page-4, 0, ordinary, true);
  adjacent_psq_load_counts = {};
  const auto resumed = run(fused_loop, page-4, 0, ordinary, true);
  assert(baseline == resumed && !resumed.failed && resumed.calls == 4);
  assert(adjacent_psq_load_counts.fast == 1 && adjacent_psq_load_counts.fallback == 1);
  const auto reference = sequence(scalar_up, false);
  assert(sequence(fused_up, false) == reference);
  assert(sequence(fused_up, true) != reference);
  assert(sequence(fused_up, false) == reference);
  std::printf("PASS %u adjacent paired-load comparisons, resumed poll and repeated sequence\n", cases);
}
