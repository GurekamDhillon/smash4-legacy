// SPDX-License-Identifier: GPL-2.0-or-later
// clang++ -std=c++20 -O3 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc
//   tests/oracle/paired_stores.cpp runtime/ppc/ppc_runtime.cpp -o paired_stores
// Check both the guest bytes and the pages a subsequent checkpoint sees.
#include "ppc.h"
#ifdef S4_LOCAL_PSQ_ZERO
#include "local_psq_zero.h"
#endif
#include <array>
#include <cstdio>
#include <cstdlib>

namespace ppc {
uint8_t* region(uint32_t, uint32_t, bool) { std::abort(); }
[[noreturn]] void fatal(Context&, const char*, uint32_t) { std::abort(); }
}

int main() {
  using namespace ppc;
  constexpr uint32_t page = 1u << PAGE_SHIFT;
  constexpr uint64_t fractions[] = {
    0, 1, (1ull << 29) - 1, 1ull << 29, 1ull << 51,
    0x123456789abcdull, 0xabcdef0123456ull, (1ull << 52) - 1
  };
  Context c{};
  std::array<uint8_t, 4 * page> memory{};
  unsigned checked = 0;
  // Every binary64 sign and exponent, including both signed zeros,
  // flush boundaries, infinities, signaling and quiet NaN payloads.
  for (uint64_t top = 0; top < 4096; ++top) for (auto fraction : fractions) {
    const uint64_t bits0 = (top << 52) | fraction;
    const uint64_t bits1 = ~bits0;
    const unsigned reg = top % 32;
    c.f[reg].u0 = bits0;
    c.f[reg].u1 = bits1;
    const uint32_t a = swapped(to_single(c.f[reg].ps0, true));
    const uint32_t b = swapped(to_single(c.f[reg].ps1, true));
    std::array<uint8_t, 16> expected;
    expected.fill(0x5a);
    std::memcpy(expected.data() + 4, &a, 4);
    std::memcpy(expected.data() + 8, &b, 4);
    // A texture consumer can leave a distinct "seen" mark. Every new
    // write must re-arm touched pages without changing adjacent marks.
    for (uint8_t mark : {0, 4}) for (uint32_t ea = 2 * page - 8; ea < 2 * page + 8; ++ea) {
      auto* window = memory.data() + ea - 4;
      std::memset(window, 0x5a, expected.size());
      // Preserve pre-existing dirty neighbors and set all touched pages.
      g_dirty[0] = g_dirty[3] = 1;
      g_dirty[1] = g_dirty[2] = mark;
#ifdef S4_LOCAL_PSQ_ZERO
      // Use the generated-unit dispatcher with W=I=0. The reference above
      // stays independent of the helper shared with the generic fast path.
      c.gqr[0] = 0x00003f00;
      psq_store(c, memory.data(), ea, reg, 0, 0);
#else
      c.gqr[ea % 8] = 0x00003f00; // ignored scale, unquantized lanes
      psq_store(c, memory.data(), ea, reg, 0, ea % 8);
#endif
      if (std::memcmp(window, expected.data(), expected.size()) ||
          c.f[reg].u0 != bits0 || c.f[reg].u1 != bits1 ||
          g_dirty[0] != 1 || g_dirty[3] != 1 ||
          g_dirty[1] != (ea < 2 * page ? 1 : mark) || g_dirty[2] != (ea + 7 >= 2 * page ? 1 : mark)) {
        std::fprintf(stderr, "FAIL paired store top=%llu ea=%u\n",
                     static_cast<unsigned long long>(top), ea);
        return 1;
      }
      ++checked;
    }
  }
  std::printf("PASS %u paired stores, source bits, byte guards and dirty pages\n", checked);
}
