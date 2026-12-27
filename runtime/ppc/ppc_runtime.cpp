// The parts of the CPU that do not need to be inline. SPDX-License-Identifier: GPL-2.0-or-later
// lswi, stswi and the paired-single loads follow Melee Unlocked's ppc_runtime.cpp and Dolphin's interpreter.
#include "ppc.h"
#include <algorithm>
#include <cfenv>
#include <limits>

namespace ppc {
#include "ppc_estimates.inc"

alignas(8) uint8_t g_dirty[PAGE_COUNT];

void set_fpscr(Context& c, uint32_t v) {
  static const int modes[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
  if ((c.fpscr ^ v) & 3) std::fesetround(modes[v & 3]);
  c.fpscr = v;
}

void lswi(Context& c, uint8_t* m, uint32_t ea, uint32_t rd, uint32_t n) {
  for (uint32_t i = 0; i < n; ++i) {
    uint32_t& r = c.r[(rd + i / 4) & 31];
    if (i % 4 == 0) r = 0;
    r |= ld8(c, m, ea + i) << (24 - 8 * (i % 4));
  }
}
void stswi(Context& c, uint8_t* m, uint32_t ea, uint32_t rs, uint32_t n) {
  for (uint32_t i = 0; i < n; ++i) st8(c, m, ea + i, c.r[(rs + i / 4) & 31] >> (24 - 8 * (i % 4)));
}

// ---- paired-single loads and stores ----
static float scale(uint32_t s, bool store) {   // 6-bit signed exponent
  const int e = s & 32 ? (int)s - 64 : (int)s;
  // Signed six-bit exponents and their negatives always give normal binary32 powers of two.
  return std::bit_cast<float>(uint32_t(127 + (store ? e : -e)) << 23);
}

void psq_load(Context& c, uint8_t* m, uint32_t ea, uint32_t rd, uint32_t w, uint32_t i) {
  const uint32_t q = c.gqr[i], type = (q >> 16) & 7;
  double v[2] = {1.0, 1.0};
  const int count = w ? 1 : 2;
  if (type == 0) {
    for (int k = 0; k < count; ++k) v[k] = from_single(ld32(c, m, ea + 4 * k));
  } else if (type >= 4) {
    const float k0 = scale((q >> 24) & 63, false);
    for (int k = 0; k < count; ++k) {
      float x;
      switch (type) {
        case 4: x = (float)(uint8_t)ld8(c, m, ea + k); break;
        case 5: x = (float)(uint16_t)ld16(c, m, ea + 2 * k); break;
        case 6: x = (float)(int8_t)ld8(c, m, ea + k); break;
        default: x = (float)(int16_t)ld16(c, m, ea + 2 * k); break;
      }
      v[k] = x * k0;
    }
  } else {
    fatal(c, "psq_l: bad type in GQR", q);
  }
  c.f[rd].ps0 = v[0]; c.f[rd].ps1 = v[1];
}

template <typename T> static uint32_t quantize(double v, float k) {
  constexpr float lo = (float)std::numeric_limits<T>::min(), hi = (float)std::numeric_limits<T>::max();
  const float x = (float)v * k;
  if (x != x) return 0;   // Dolphin's interpreter leaves this one undefined
  return (uint32_t)(T)(x < lo ? lo : x > hi ? hi : x);
}

void psq_store(Context& c, uint8_t* m, uint32_t ea, uint32_t rs, uint32_t w, uint32_t i) {
  const uint32_t q = c.gqr[i], type = q & 7;
  const double v[2] = {c.f[rs].ps0, c.f[rs].ps1};
  const int count = w ? 1 : 2;
  const float k0 = scale((q >> 8) & 63, true);
  for (int k = 0; k < count; ++k) {
    switch (type) {
      case 0: st32(c, m, ea + 4 * k, to_single(v[k], true)); break;
      case 4: st8(c, m, ea + k, quantize<uint8_t>(v[k], k0)); break;
      case 5: st16(c, m, ea + 2 * k, quantize<uint16_t>(v[k], k0)); break;
      case 6: st8(c, m, ea + k, quantize<int8_t>(v[k], k0)); break;
      case 7: st16(c, m, ea + 2 * k, quantize<int16_t>(v[k], k0)); break;
      default: fatal(c, "psq_st: bad type in GQR", q);
    }
  }
}
}  // namespace ppc
