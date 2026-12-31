// SPDX-License-Identifier: GPL-3.0-or-later
// One identity check for both independent, session-scoped US v304 rules.
#pragma once
#include "auto_landing.h"
#include "legacy_dash.h"
#include <vector>

namespace os::legacy_parameters {
template<class CRC>
inline bool apply(uint8_t* p, uint32_t made, uint32_t total, uint32_t adler, CRC crc) {
  if (!legacy_dash::enabled) return auto_landing::decoded(p,made,total,adler,crc);
  if (!auto_landing::matches(p,made,total,adler,crc)) return false;
  if (!auto_landing::enabled) return legacy_dash::active.apply({p,made});

  // If either rule fails, publish neither. Allocate only on this rare
  // combined, complete load. No new work on ordinary simulation ticks.
  std::vector<uint8_t> candidate(p,p+made);
  if (!legacy_dash::active.apply(candidate) || !auto_landing::shorten(candidate)) return false;
  std::copy(candidate.begin(),candidate.end(),p);
  return true;
}
}  // namespace os::legacy_parameters
