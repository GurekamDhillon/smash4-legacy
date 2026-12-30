// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only translation unit. Expose the generic path for the same inputs
// that normally short-circuit to two direct RAM words. No production flags.
#include "../../runtime/ppc/ppc_runtime.cpp"

namespace ppc {
void reference_load(Context& c, uint8_t* m, uint32_t ea, uint32_t r, uint32_t w, uint32_t i) {
    load_lanes(c, m, ea, r, w, i);
}
void reference_store(Context& c, uint8_t* m, uint32_t ea, uint32_t r, uint32_t w, uint32_t i) {
    store_lanes(c, m, ea, r, w, i);
}
}
