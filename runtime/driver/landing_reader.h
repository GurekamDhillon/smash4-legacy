// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only ownership and motion view for the US v304 offline jump pilot.
// Each read is bounded before narrowing. Re-resolve the manager, registry
// and module links on every sample, including every re-simulated frame.
#pragma once
#include "landing_jump.h"

namespace driver::landing {
template<class Read>
std::optional<Actors> observe(Read read, uint32_t limit,
                              std::array<uint32_t,PLAYERS>* clock_addresses = nullptr) {
  std::array<uint32_t,PLAYERS> addresses{};
  bool ok = true;
  const auto word = [&](uint32_t base, uint32_t offset = 0u) -> uint32_t {
    if (!ok || base < 0x10000000u || (base & 3) || base >= limit ||
        limit-base < 4 || offset > limit-base-4) { ok = false; return 0; }
    const std::optional<uint32_t> v = read(base+offset);
    if (!v) ok = false;
    return v.value_or(0);
  };
  const auto manager = word(0x102f7024);
  const auto count = word(manager,24);
  if (!ok || count < PLAYERS || count > 8) return {};
  const auto registry = word(word(0x1035184c));
  const auto pool = word(registry);
  const auto capacity = word(registry,8);
  // Twelve bits of the full handle select the registry slot.
  if (!ok || !capacity || capacity > 4096 || (pool & 3)) return {};
  Actors result{};
  uint32_t first_entry = 0;
  for (unsigned i = 0; i < PLAYERS; ++i) {
    const auto e = word(manager,36+4*i);
    if (!ok || (i && e == first_entry) || word(e,12) != 1 || word(e,0xdb4) != 1) return {};
    if (!i) first_entry = e;
    const auto b = word(e,0xdc0);
    const auto h = word(b), kind = word(b,4), a = word(b,12);
    const auto slot = (h>>16) & 4095;
    if (!ok || (h>>28) || slot >= capacity || pool < 0x10000000u ||
        uint64_t(pool)+uint64_t(slot)*0x76b0 != b || uint64_t(b)+0x76b0 > limit ||
        word(b,8) != i || kind >= 58 || word(b,36) != 0x10126c98 ||
        ((word(b,28)>>8)&255) < 4 || a != b+560 || word(a) != h) return {};
    const auto r = word(a,32), m = word(a,0x44);
    if (!ok || r != word(a,29284) || word(r) != 0x1012d42c || word(r,156) != a ||
        m != word(a,0x727c) || word(m) != 0x1012ccec || word(m,4) != a) return {};
    result[i] = {i,h,kind,word(r,160)>>16,word(m,0x38),word(m,0x3c),
                 word(m,0x40),word(m,0x44),word(m,0x48)};
    if (!ok) return {};
    addresses[i] = m + 0x3c;
  }
  if (result[0].handle == result[1].handle) return {};
  if (clock_addresses) *clock_addresses = addresses;
  return result;
}
}  // namespace driver::landing
