// SPDX-License-Identifier: GPL-2.0-or-later
// Private CPU experiment. Force-include on the selected generated units
// only. Keep ppc.h and all shared inline definitions identical across TUs.
#pragma once
#include "ppc.h"
#if (defined(S4_LOCAL_PAIR_MATH) || defined(S4_LOCAL_INLINE_PSQ)) && defined(__SSE2__)
#include <emmintrin.h>
#endif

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
#if defined(S4_LOCAL_INLINE_PSQ)
// Diagnostic builds can widen two unquantized single-precision lanes in one
// instruction. Leave mapped memory, partial reads and special encodings on
// the scalar route. In particular a conversion must never quiet a guest sNaN.
S4_HOT void step_psq_load(Context& c, uint8_t* m, uint32_t ea, uint32_t rd,
                          uint32_t w, uint32_t i) {
#if defined(__SSE2__)
  if (!w && S4_LIKELY(!(c.gqr[i] & 0x70000u) && ea <= RAM_SIZE - 8)) {
    static_assert(sizeof(FPR) == sizeof(__m128d));
    const uint64_t pair = ld64(c, m, ea);
    __m128i lanes = _mm_setzero_si128();
    std::memcpy(&lanes, &pair, sizeof pair);
    const __m128i mask = _mm_set1_epi32(0x7f800000);
    const __m128i special = _mm_cmpeq_epi32(_mm_and_si128(lanes, mask), mask);
    if (S4_LIKELY(!_mm_movemask_epi8(special))) {
      // ld64 swaps the entire word. Put the high half in the first lane.
      const auto ordered = _mm_shuffle_epi32(lanes, _MM_SHUFFLE(3, 2, 0, 1));
      const auto result = _mm_cvtps_pd(_mm_castsi128_ps(ordered));
      std::memcpy(&c.f[rd], &result, sizeof result);
      return;
    }
  }
#endif
  psq_load(c, m, ea, rd, w, i);
}
#endif

#if defined(S4_LOCAL_PAIR_MATH)
// Opt-in only. Both sources must be consumed before either destination
// lane is changed. FPR has double alignment, not vector alignment.
enum class PairOp { Add, Sub, Mul };
template<PairOp op>
[[gnu::noinline]] inline void scalar_pair(const Context& c, FPR& dst, const FPR& a, const FPR& b) {
  const auto lane = [&](double x, double y) {
    if constexpr (op == PairOp::Add) return fs(c, add(x, y));
    if constexpr (op == PairOp::Sub) return fs(c, sub(x, y));
    return fs(c, mul(x, f25(y)));
  };
  const double x = lane(a.ps0, b.ps0), y = lane(a.ps1, b.ps1);
  dst.ps0 = x;
  dst.ps1 = y;
}
template<PairOp op>
S4_HOT void step_pair(const Context& c, FPR& dst, const FPR& a, const FPR& b) {
#if defined(__SSE2__)
  if constexpr (op == PairOp::Mul) {
    if ((bits(b.ps0) | bits(b.ps1)) & 0xFFFFFFFull)
      return scalar_pair<op>(c, dst, a, b);
  }
  static_assert(sizeof(FPR) == sizeof(__m128d));
  __m128d x, y, r;
  std::memcpy(&x, &a, sizeof x);
  std::memcpy(&y, &b, sizeof y);
  if constexpr (op == PairOp::Add) r = _mm_add_pd(x, y);
  else if constexpr (op == PairOp::Sub) r = _mm_sub_pd(x, y);
  else r = _mm_mul_pd(x, y);
  // Unordered results need PPC NaN selection. Tiny results must respect
  // FPSCR_NI before rounding. Signed zeros can use the ordinary conversion.
  const auto mag = _mm_andnot_pd(_mm_set1_pd(-0.0), r);
  const auto ok = _mm_or_pd(_mm_cmpge_pd(mag, _mm_set1_pd(0x1p-126)),
                            _mm_cmpeq_pd(mag, _mm_setzero_pd()));
  if (S4_LIKELY(_mm_movemask_pd(ok) == 3)) {
    const auto result = _mm_cvtps_pd(_mm_cvtpd_ps(r));
    std::memcpy(&dst, &result, sizeof result);
    return;
  }
#endif
  scalar_pair<op>(c, dst, a, b);
}
#endif
}
// Redirect only the generator's direct calls after the normal PPC header.
#ifdef S4_LOCAL_STEP_MATH
#ifdef S4_LOCAL_INLINE_PSQ
#define psq_load(...) step_psq_load(__VA_ARGS__)
#endif
#define fs(...) step_fs(__VA_ARGS__)
#define f25(...) step_factor(__VA_ARGS__)
#define madds(...) step_mac<false>(__VA_ARGS__)
#define msubs(...) step_mac<true>(__VA_ARGS__)
#endif
