// SPDX-License-Identifier: GPL-2.0-or-later
// Private CPU experiment. Force-include on the selected generated units
// only. Keep ppc.h and all shared inline definitions identical across TUs.
#pragma once
#include "ppc.h"

namespace ppc {
// Unsigned subtraction excludes both signed zeros from the tiny range.
S4_HOT bool tiny_nonzero(uint64_t raw, double limit) {
  return (raw << 1) - 1 < (bits(limit) << 1) - 1;
}
S4_HOT double step_fs(const Context& c, double x) {
  if (S4_LIKELY(!tiny_nonzero(bits(x), 0x1p-126))) return (double)(float)x;
  return tiny_single(c.fpscr, x);
}
S4_HOT double step_f25(double d) {
  const uint64_t i = bits(d);
  if (S4_LIKELY(!tiny_nonzero(i, 0x1p-1022)))
    return std::bit_cast<double>((i + 0x8000000ull) & 0xFFFFFFFFF0000000ull);
  return f25_subnormal(i);
}
// A widened single is already on the 25-bit grid. This bit test also
// holds for signed zeros and NaN payloads. On double subnormals f25
// discards fewer low bits, so a zero low 28 still guarantees identity.
S4_HOT double step_factor(double d) {
  return S4_LIKELY((bits(d) & 0xFFFFFFFull) == 0) ? d : step_f25(d);
}
template<bool subtract>
S4_HOT double step_mac(double a, double c, double b) {
  const double k = step_factor(c);
  const double addend = subtract ? -b : b;
  const double r = std::fma(a, k, addend);
  if (S4_LIKELY(r == r && (bits(r) & 0x1FFFFFFFull) != 0x10000000ull)) return r;
  return r == r ? fix_tie(r, a, k, addend) : nan_result(a, b, c);
}
}
// Redirect only the generator's direct calls after the normal PPC header.
#ifdef S4_LOCAL_STEP_MATH
#define fs(...) step_fs(__VA_ARGS__)
#define f25(...) step_factor(__VA_ARGS__)
#define madds(...) step_mac<false>(__VA_ARGS__)
#define msubs(...) step_mac<true>(__VA_ARGS__)
#endif
