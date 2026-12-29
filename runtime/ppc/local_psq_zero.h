// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "ppc.h"

namespace ppc {
void psq00_load(Context&, uint8_t*, uint32_t ea, uint32_t rd);
void psq00_store(Context&, uint8_t*, uint32_t ea, uint32_t rs);

// Generated code supplies W and I as literals. With W=I=0 the callee
// needs only four arguments, all in registers under the Windows x64 ABI.
// Never specialize the current value of the guest quantization register.
template<unsigned W, unsigned I>
inline void local_psq_load(Context& c, uint8_t* m, uint32_t ea, uint32_t r) {
  if constexpr (W == 0 && I == 0) psq00_load(c, m, ea, r);
  else psq_load(c, m, ea, r, W, I);
}
template<unsigned W, unsigned I>
inline void local_psq_store(Context& c, uint8_t* m, uint32_t ea, uint32_t r) {
  if constexpr (W == 0 && I == 0) psq00_store(c, m, ea, r);
  else psq_store(c, m, ea, r, W, I);
}
}  // namespace ppc

// Limit substitution to selected generated units. Never include these
// macros when compiling the independent scalar runtime or the helpers.
#ifdef S4_LOCAL_PSQ_ZERO
#define psq_load(c, m, ea, r, w, i) local_psq_load<w, i>(c, m, ea, r)
#define psq_store(c, m, ea, r, w, i) local_psq_store<w, i>(c, m, ea, r)
#endif
