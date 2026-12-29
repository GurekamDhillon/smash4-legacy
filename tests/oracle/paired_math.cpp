// SPDX-License-Identifier: GPL-2.0-or-later
// clang++ -std=c++20 -O3 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc tests/oracle/paired_math.cpp
#include <cfenv>
#include <cstdio>
#include <cstdlib>
#include <random>
#define S4_LOCAL_PAIR_MATH 1
#include "local_step_math.h"
#undef fs
#undef f25

namespace {
using namespace ppc;
unsigned checks;

template<PairOp op>
[[gnu::noinline]] double reference(const Context& c, double x, double y) {
  if constexpr (op == PairOp::Add) return fs(c, add(x, y));
  if constexpr (op == PairOp::Sub) return fs(c, sub(x, y));
  return fs(c, mul(x, f25(y)));
}

template<PairOp op>
[[gnu::noinline]] void compare(const Context& c, FPR a, FPR b) {
  const auto x = bits(reference<op>(c, a.ps0, b.ps0));
  const auto y = bits(reference<op>(c, a.ps1, b.ps1));
  struct alignas(16) Storage { uint64_t pad; FPR regs[3]; };
  for (unsigned d = 0; d < 3; ++d) {
    Storage v{0, {a, b, {}}};
    step_pair<op>(c, v.regs[d], v.regs[0], v.regs[1]);
    if (bits(v.regs[d].ps0) != x || bits(v.regs[d].ps1) != y) {
      std::fprintf(stderr, "mismatch op=%d dst=%u fpscr=%u check=%u\n", int(op), d, c.fpscr, checks);
      std::exit(1);
    }
    ++checks;
  }
}
}

int main() {
  Context c{};
  const int saved = std::fegetround();
  for (int mode : {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
    if (std::fesetround(mode)) return 2;
    for (unsigned ni : {0u, unsigned(FPSCR_NI)}) {
      c.fpscr = ni;
      const auto test = [&](FPR a, FPR b) {
        compare<PairOp::Add>(c, a, b);
        compare<PairOp::Sub>(c, a, b);
        compare<PairOp::Mul>(c, a, b);
      };
      const double edge[] = {0., -0., 1., -1., 0x1p-24, 0x1p-149, -0x1p-127,
        0x1p-126, 0x1p-1074, 0x1p128, 0x1.fffffffffffffp1023,
        from_single(0x7f800000), from_single(0xff800000), from_single(0x7fc00001),
        from_single(0xff800007), 0x1.0000008p0, 0x1.0000008000001p0};
      for (auto x : edge) for (auto y : edge) {
        test({x, 1.25}, {y, -0.5});
        test({-1.5, y}, {2., x});
      }
      std::mt19937_64 gen(409);
      auto raw = [&]() { return std::bit_cast<double>(uint64_t(gen())); };
      for (unsigned i = 0; i < 20000; ++i) {
        test({raw(), raw()}, {raw(), raw()});
        test({raw(), raw()}, {from_single(uint32_t(gen())), from_single(uint32_t(gen()))});
      }
    }
  }
  if (std::fesetround(saved)) return 2;
  std::printf("PASS %u pair checks, three destinations, both NI settings, four rounding modes\n", checks);
}
