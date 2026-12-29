// SPDX-License-Identifier: GPL-2.0-or-later
// Synthetic inputs only. Run through test_inline_psq.py for separate compilation.
#include <array>
#include <cstdio>
#include <cstdlib>
#include "local_step_math.h"

#if !defined(psq_load)
#error "Expected the generated paired-load call sites to be redirected"
#endif

namespace ppc {
struct Access {
  uint32_t offset, size;
  bool write;
  bool operator==(const Access&) const = default;
};
static std::array<uint8_t, 16> mapped;
static std::array<Access, 2> calls;
static unsigned limit, count;
static constexpr unsigned mapped_page = RAM_SIZE >> PAGE_SHIFT;

uint8_t* region(uint32_t ea, uint32_t bytes, bool write) {
  const auto at = ea - MEM1_BASE;
  if (count >= calls.size()) std::abort();
  calls[count++] = {at, bytes, write};
  if (at >= limit || bytes > limit - at) return nullptr;
  if (write) g_dirty[mapped_page] = 1;
  return mapped.data() + at;
}
[[noreturn]] void fatal(Context&, const char*, uint32_t address) { throw address; }
}

namespace {
using namespace ppc;
constexpr unsigned page = 1u << PAGE_SHIFT;
struct Result {
  std::array<uint8_t, 2 * page> ram{};
  decltype(mapped) aux{};
  decltype(calls) accesses{};
  std::array<uint8_t, 4> dirty{};
  std::array<uint64_t, 64> lanes{};
  uint32_t fault{};
  bool failed{};
  bool operator==(const Result&) const = default;
};

struct Case {
  uint32_t ea, width, index, q;
  uint32_t a, b;
  unsigned available = mapped.size();
};

template<bool optimized>
Result run(const Case& test) {
  Result result;
  Context c{};
  auto* m = result.ram.data();
  result.ram.fill(0xa5);
  mapped.fill(0x5a);
  limit = test.available;
  count = 0;
  calls = {};
  c.gqr[test.index] = test.q;
  const unsigned reg = test.index == 0 ? 31 : 0;
  c.f[reg].ps0 = 42.0;
  c.f[reg].ps1 = -17.0;
  auto* target = test.ea <= result.ram.size() - 8 ? m + test.ea : mapped.data() + 1;
  const uint64_t words = swapped((uint64_t(test.a) << 32) | test.b);
  std::memcpy(target, &words, 8);
  g_dirty[0] = g_dirty[1] = g_dirty[mapped_page] = 0;
  g_dirty[2] = 2;  // an unrelated, already-marked page
  try {
    if constexpr (!optimized) {
      // The parenthesized name bypasses the function-like macro.
      (ppc::psq_load)(c, m, test.ea, reg, test.width, test.index);
    } else if (!test.width && !test.index) {
      // The common generated form has constant W, I and FPR operands.
      ppc::psq_load(c, m, test.ea, 31, 0, 0);
    } else {
      ppc::psq_load(c, m, test.ea, reg, test.width, test.index);
    }
  } catch (uint32_t fault) {
    result.failed = true;
    result.fault = fault;
  }
  result.aux = mapped;
  result.accesses = calls;
  result.dirty = {g_dirty[0], g_dirty[1], g_dirty[2], g_dirty[mapped_page]};
  std::memcpy(result.lanes.data(), c.f, sizeof c.f);
  return result;
}

unsigned checked;
void compare(const Case& t) {
  const auto expected = run<false>(t);
  const auto actual = run<true>(t);
  if (actual != expected || actual.dirty != std::array<uint8_t, 4>{0, 0, 2, 0}) {
    std::fprintf(stderr, "paired load mismatch case %u, width %u, GQR %u, type/scale %08x\n",
                 checked, t.width, t.index, t.q);
    std::exit(1);
  }
  ++checked;
}
}

int main() {
  // Signed zero, subnormals, both sides of minimum normal, largest finite,
  // infinities and both signaling and quiet NaNs with distinct payloads.
  constexpr uint32_t words[] = {
    0, 0x80000000, 1, 0x807fffff, 0x00800000, 0x3f800000, 0xc0f00000,
    0x7f7fffff, 0x7f800000, 0xff800000, 0x7f800001, 0xffc12345};
  for (unsigned w : {0u, 1u}) {
    for (unsigned ea = page - 8; ea <= page + 7; ++ea) {
      for (auto a : words) for (auto b : words)
        compare({ea, w, 0, 0, a, b});
    }
    // Vary GQR, type, signed scaling and the ignored store mode bits.
    for (unsigned i : {0u, 7u}) for (unsigned mode = 0; mode < 8; ++mode)
      for (unsigned scale : {0u, 31u, 32u, 63u}) {
        const auto q = (mode << 16) | (scale << 24);
        compare({page - 1, w, i, q, 0x01ff7f80u, 0x807fff80u});
        compare({page - 3, w, i, q | 5, 0xffff0123u, 0x807fff80u});
      }
    // Restrict the mapping to force a first- or second-lane fault.
    for (unsigned available : {0u, 5u, 9u})
      compare({MEM1_BASE + 1, w, 0, 0, 0x3fa00000, 0xc0f00000, available});
    for (unsigned ea : {RAM_SIZE, 0xfffffffdu})
      compare({ea, w, 0, 0, 0, 0});
  }
  std::printf("PASS %u paired-transfer differential cases\n", checked);
}
