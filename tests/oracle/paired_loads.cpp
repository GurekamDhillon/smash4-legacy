// SPDX-License-Identifier: GPL-2.0-or-later
// Compare the out-of-line psq_load against scalar lane conversion.
#include "ppc.h"
#include <initializer_list>
#include <cfenv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
namespace ppc {
  uint8_t* region(uint32_t, uint32_t, bool) { std::exit(3); }
  [[noreturn]] void fatal(Context&, const char*, uint32_t) { std::exit(4); }
}
int main() {
  using namespace ppc;
  Context c{};
  alignas(64) uint8_t mem[3u<<PAGE_SHIFT]{};
  uint32_t seed=0x534D3448u;
  auto next=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
  unsigned cases=0;
  for(int mode : {FE_TONEAREST,FE_TOWARDZERO,FE_UPWARD,FE_DOWNWARD}) {
    if (std::fesetround(mode))return 11;
    std::feclearexcept(FE_ALL_EXCEPT);
    for(unsigned i=0; i<(1u<<18);++i) {
      unsigned ea=(1u<<PAGE_SHIFT)-8+(i&15);
      unsigned rd=(i>>4)&31;
      unsigned gqr=(i>>9)&7;
      c.gqr[gqr]=next()&~(7u<<16);
      uint32_t a=(next() & 0x807fffffu)|((i&255u)<<23);
      uint32_t b=(next() & 0x807fffffu)|(((i>>8)&255u)<<23);
      st32(c,mem,ea,a);st32(c,mem,ea+4,b);
      psq_load(c,mem,ea,rd,0,gqr);
      if(c.f[rd].u0!=bits(from_single(a)) || c.f[rd].u1!=bits(from_single(b)))return 12;
      ++cases;
    }
    if(std::fetestexcept(FE_INVALID))return 13;
  }
  std::fesetround(FE_TONEAREST);
  std::printf("PASS %u paired loads, 4 rounding modes, all exponent pairs, no invalid flags\n",cases);
}
