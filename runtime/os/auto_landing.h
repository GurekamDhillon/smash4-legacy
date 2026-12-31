// SPDX-License-Identifier: GPL-3.0-or-later
// Offline Legacy only. This is a load-time overlay, never a write to the install.
// One host boots one guest at a time. The rule is fixed before the first tick.
// All derived data lives in guest RAM and follows normal checkpoint restores.
#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#include <span>

namespace os::auto_landing {
inline bool enabled = false;
constexpr unsigned rows = 65, fields = 354, size = 13 + rows * fields * 5;
static_assert(size == 115063);

inline uint32_t word(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

// Validate all rows before the first store. Fields 28..32 are N/F/B/U/D
// LandingAir parameters. Leave the title's auto-cancel decision, rate
// modifier, motion selection and ordinary landings alone.
inline bool shorten(std::span<uint8_t> data) {
  if (data.size() != size || word(data.data()+9) != rows) return false;
  const auto field = [&](unsigned i, unsigned k) {
    return data.data() + 13 + 5*(i*fields + k);
  };
  for (unsigned i = 0; i < rows; ++i) {
    const auto* id = field(i,0);
    if (id[0] != 5 || word(id+1) != i) return false;
    for (unsigned k = 28; k <= 32; ++k) {
      const auto* p = field(i,k);
      const float lag = std::bit_cast<float>(word(p+1));
      if (*p != 7 || !(lag >= 1 && lag <= 255) || lag != float(unsigned(lag))) return false;
    }
  }
  for (unsigned i = 0; i < rows; ++i) {
    for (unsigned k = 28; k <= 32; ++k) {
      auto* p = field(i,k)+1;
      const unsigned lag = unsigned(std::bit_cast<float>(word(p)));
      const auto bits = std::bit_cast<uint32_t>(float(std::max(1u,lag/2)));
      for (unsigned j = 0; j < 4; ++j) p[j] = uint8_t(bits >> (24-8*j));
    }
  }
  return true;
}

// Only a complete single-call decode of the known US v304 table can match.
// Check both fingerprints on the original bytes before applying the overlay.
// No applied-once cache. Replaying a decode must produce the same result.
template<class CRC>
inline bool matches(const uint8_t* p, uint32_t made, uint32_t total, uint32_t adler, CRC crc) {
  return p && made == size && total == size && adler == 0xbd18d9fdu &&
         crc(0,p,size) == 0x9bb67f12u;
}
template<class CRC>
inline bool decoded(uint8_t* p, uint32_t made, uint32_t total, uint32_t adler, CRC crc) {
  return enabled && matches(p,made,total,adler,crc) && shorten({p,size});
}
}  // namespace os::auto_landing
