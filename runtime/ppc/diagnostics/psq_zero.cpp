// SPDX-License-Identifier: GPL-2.0-or-later
// Only w=0, i=0 are known at emission time. GQR[0] remains guest-controlled.
#include "local_psq_zero.h"

namespace ppc {
void psq00_load(Context& c, uint8_t* m, uint32_t ea, uint32_t rd) {
  if ((c.gqr[0] & 0x70000u) || ea > RAM_SIZE - 8)
    return psq_load(c, m, ea, rd, 0, 0);
  const double a = from_single(ld32(c, m, ea));
  const double b = from_single(ld32(c, m, ea + 4));
  c.f[rd].ps0 = a;
  c.f[rd].ps1 = b;
}

void psq00_store(Context& c, uint8_t* m, uint32_t ea, uint32_t rs) {
  if ((c.gqr[0] & 7u) || ea > RAM_SIZE - 8)
    return psq_store(c, m, ea, rs, 0, 0);
  const double a = c.f[rs].ps0, b = c.f[rs].ps1;
  // Keep both writes, their order, and the existing dirty-page path.
  st32(c, m, ea, to_single(a, true));
  st32(c, m, ea + 4, to_single(b, true));
}
}
