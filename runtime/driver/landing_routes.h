// SPDX-License-Identifier: GPL-3.0-or-later
// Shared offline routes for the US v304 two-fighter pilot.
#pragma once
#include "landing_jump.h"
#include "../../game/parameters.h"

namespace driver::neutral {
// The five parameter selectors are distinct even where base lags agree.
// Limit this path to the two fighters with paired native landing probes.
constexpr uint32_t neutral_lag=0x300001c;
struct Route {
  gameplay::Aerial side;
  float gameplay::Parameters::*field;
  uint32_t attack, landing, selector;
  unsigned first_lag, second_lag;
};
inline constexpr Route routes[]={
  {gameplay::Aerial::Neutral,&gameplay::Parameters::landingairn_lag,104,109,neutral_lag,14,16},
  {gameplay::Aerial::Forward,&gameplay::Parameters::landingairf_lag,105,110,0x300001d,22,16},
  {gameplay::Aerial::Back,&gameplay::Parameters::landingairb_lag,106,111,0x300001e,16,18},
  {gameplay::Aerial::Up,&gameplay::Parameters::landingairhi_lag,107,112,0x300001f,12,18},
  {gameplay::Aerial::Down,&gameplay::Parameters::landingairlw_lag,108,113,0x3000020,20,22},
};
} // namespace driver::neutral

namespace driver::landing {
// The four directional clips for each pilot have 30 intervals. The
// initializer divides that duration by lag plus the common modifier.
// The first possible action still uses the unscaled integer lag.
// Only compare exact rate words at the two verified durations, never
// round an arbitrary observed animation rate into a recovery time.
constexpr uint32_t directional_rate(unsigned ticks) {
  const float lag = float(ticks);
  const float extra = lag * 0.35f;
  return std::bit_cast<uint32_t>(30.f / (lag + extra));
}
inline constexpr auto directional_rows = [] {
  std::array<Timing,16> rows{};
  unsigned at=0;
  for (uint32_t kind : {11u,23u}) {
    for (const auto& route : neutral::routes) {
      if (route.landing==109) continue;  // independent neutral-air checks
      const auto base = kind==11 ? route.first_lag : route.second_lag;
      for (unsigned ticks : {base,base/2})
        rows[at++]={kind,route.landing,directional_rate(ticks),ticks};
    }
  }
  return rows;
}();

// A private calibration replaces the entire directional set. Never
// silently substitute a derived row when a local rate does not match.
constexpr std::span<const Timing> select_timings(std::span<const Timing> local,bool directional) {
  if (!local.empty() || !directional) return local;
  return directional_rows;
}
} // namespace driver::landing
