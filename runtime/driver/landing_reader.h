// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only ownership and motion view for the US v304 offline jump pilot.
// Each read is bounded before narrowing. Re-resolve the manager, registry
// and module links on every sample, including every re-simulated frame.
#pragma once
#include "landing_jump.h"

namespace driver::landing {
namespace detail {
// Keep the checked module pointers with the actor. Resolving them again
// through the manager could associate a different object with this handle.
struct ActorModules {
  Actor actor{};
  uint32_t accessor{}, status{}, motion{};
};
using Slots = std::array<ActorModules,PLAYERS>;

template<bool AllowVacancy,class Read>
std::optional<Slots> slots(Read& read, uint32_t limit) {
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
  Slots result{};
  uint32_t first_entry = 0;
  for (unsigned i = 0; i < PLAYERS; ++i) {
    const auto e = word(manager,36+4*i);
    if (!ok || (i && e == first_entry)) return {};
    if (!i) first_entry = e;
    // A vacancy needs an explicitly read null slot or an entirely
    // cleared entry. A missing read, partial teardown or stale object
    // makes ownership ambiguous and invalidates the whole sample.
    if (!e) {
      if constexpr (AllowVacancy) continue;
      return {};
    }
    const auto active=word(e,12), count_here=word(e,0xdb4), b=word(e,0xdc0);
    if (!ok) return {};
    if constexpr (AllowVacancy) {
      if (!active && !count_here && !b) continue;
    }
    if (active!=1 || count_here!=1) return {};
    const auto h = word(b), kind = word(b,4), a = word(b,12);
    const auto slot = (h>>16) & 4095;
    if (!ok || (h>>28) || slot >= capacity || pool < 0x10000000u ||
        uint64_t(pool)+uint64_t(slot)*0x76b0 != b || uint64_t(b)+0x76b0 > limit ||
        word(b,8) != i || kind >= 58 || word(b,36) != 0x10126c98 ||
        ((word(b,28)>>8)&255) < 4 || a != b+560 || word(a) != h) return {};
    const auto r = word(a,32), m = word(a,0x44);
    if (!ok || r != word(a,29284) || word(r) != 0x1012d42c || word(r,156) != a ||
        m != word(a,0x727c) || word(m) != 0x1012ccec || word(m,4) != a) return {};
    result[i] = {{i,h,kind,word(r,160)>>16,word(m,0x38),word(m,0x3c),
                  word(m,0x40),word(m,0x44),word(m,0x48)},a,r,m};
    if (!ok) return {};
  }
  if (!result[0].accessor && !result[1].accessor) return {};
  if (result[0].accessor && result[1].accessor &&
      result[0].actor.handle == result[1].actor.handle) return {};
  return result;
}
} // namespace detail

template<class Read>
std::optional<Actors> observe(Read read, uint32_t limit,
                              std::array<uint32_t,PLAYERS>* clock_addresses = nullptr) {
  const auto slots=detail::slots<false>(read,limit);
  if (!slots) return {};
  Actors result{};
  for (unsigned i=0;i<PLAYERS;++i) {
    result[i]=(*slots)[i].actor;
    if (clock_addresses) (*clock_addresses)[i]=(*slots)[i].motion+0x3c;
  }
  return result;
}

// Keep strict observe() for match evidence. Offline mechanics can retain
// one checked fighter while the opposite slot is explicitly vacant.
template<class Read>
std::optional<ActiveActors> observe_active(Read read, uint32_t limit,
                                          std::array<uint32_t,PLAYERS>* clock_addresses = nullptr) {
  if (clock_addresses) *clock_addresses = {};
  const auto slots = detail::slots<true>(read,limit);
  if (!slots) return {};
  ActiveActors result{};
  for (unsigned i=0; i<PLAYERS; ++i) {
    const auto& slot = (*slots)[i];
    if (!slot.accessor) continue;
    result[i] = slot.actor;
    if (clock_addresses) (*clock_addresses)[i] = slot.motion + 0x3c;
  }
  return result;
}

// Use only the address resolved in the same sample. A missing clock can
// never become a write at guest address 3.
inline std::optional<uint32_t> takeoff_byte(const std::optional<Actor>& actor, uint32_t clock) {
  if (!actor || !clock || !short_of_takeoff(*actor)) return {};
  return clock + 3;
}
}  // namespace driver::landing
