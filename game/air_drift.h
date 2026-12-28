// SPDX-License-Identifier: GPL-3.0-or-later
// Ordinary airborne self-acceleration only. Reference: Melee ft/ftcommon.c,
// ftCommon_CalcSelfAccel_DriftFrom and ftCommon_CalcSelfAccel_AccelToVelClampedFrom.
// Pass the processed stick and self velocity, never launch velocity. The separate
// horizontal limit (ftCo_DatAttrs +0x78) is absent from s4-parameters-v1.
#pragma once
#include "parameters.h"
#include "../net/session_types.h"
#include <optional>

namespace gameplay {
inline bool valid_drift(const Parameters& p, float horizontal_limit) {
    for (float v : {horizontal_limit, p.air_drift_max, p.air_drift_stick_mul,
                    p.aerial_drift_base, p.aerial_friction})
        if (!(v > 0 && v < 10000.f)) return false;
    return true;
}
inline std::optional<float> air_drift(mu_net::GameplayProfile profile, const Parameters& p,
                                     float horizontal_limit, float speed, float stick) {
    if (profile != mu_net::GameplayProfile::Legacy || !std::isfinite(speed) ||
        !(stick >= -1.f && stick <= 1.f) || !valid_drift(p,horizontal_limit)) return std::nullopt;

    const float target = stick * p.air_drift_max;
    if (target == 0)
        return std::clamp(-speed, -p.aerial_friction, p.aerial_friction);

    const float push = stick * p.air_drift_stick_mul +
                       (stick > 0 ? p.aerial_drift_base : -p.aerial_drift_base);
    // A reversal receives the full acceleration. Same-direction excess speed
    // bleeds off under friction before the separate horizontal limit applies.
    if (speed * push < 0) return push;
    const bool right = push > 0;
    if (right ? speed + push <= target : speed + push >= target) return push;
    float delta = right ? -p.aerial_friction : p.aerial_friction;
    if (right ? speed + delta < target : speed + delta > target)
        delta = target - speed;
    if (right ? speed + delta > horizontal_limit : speed + delta < -horizontal_limit)
        delta = (right ? horizontal_limit : -horizontal_limit) - speed;
    return delta;
}
} // namespace gameplay
