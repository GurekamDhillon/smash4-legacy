// SPDX-License-Identifier: GPL-3.0-or-later
// Values come from the user's local reference. No fighter tables are compiled in.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <istream>
#include <string>

namespace gameplay {
struct Parameters {
    float walk_accel_mul, walk_accel_base, walk_max_vel, ground_friction;
    float dash_initial_velocity, dash_accel_mul, dash_accel_base, dash_max_velocity;
    float jump_startup_time, jump_h_initial_velocity, jump_v_initial_velocity;
    float ground_to_air_jump_momentum_multiplier, jump_h_max_velocity, hop_v_initial_velocity;
    float air_jump_v_multiplier, air_jump_h_multiplier, gravity, terminal_velocity;
    float air_drift_stick_mul, aerial_drift_base, air_drift_max, aerial_friction;
    float fast_fall_velocity, standing_turn_frames, weight, normal_landing_lag;
    float landingairn_lag, landingairf_lag, landingairb_lag, landingairhi_lag, landingairlw_lag;
    unsigned max_jumps;
};
struct Rules {
    float launch_speed_per_knockback, hitstun_per_knockback, launch_speed_decay;
    float shield_health, air_dodge_speed, air_dodge_decay, air_dodge_landing_lag;
};
struct Entry {
    std::string code;
    Parameters stats;
};
struct Table {
    Rules rules{};
    std::array<Entry, 23> fighters{};
    const Parameters* find(const std::string& code) const {
        for (const auto& f : fighters) if (!code.empty() && code == f.code) return &f.stats;
        return nullptr;
    }
    // read into a temporary so a malformed file can never partly change a match.
    bool load(std::istream& file) {
        Table next;
        std::string key;
        auto field = [&](const char* name, float& out) {
            uint32_t raw = 0;
            if (!(file >> key >> raw) || key != name) return false;
            out = std::bit_cast<float>(raw);
            return std::isfinite(out) && out >= 0 && out < 10000;
        };
        if (!(file >> key) || key != "s4-parameters-v1") return false;
        auto& r = next.rules;
#define RULE(name) if (!field(#name, r.name)) return false
        RULE(launch_speed_per_knockback);
        RULE(hitstun_per_knockback);
        RULE(launch_speed_decay);
        RULE(shield_health);
        RULE(air_dodge_speed);
        RULE(air_dodge_decay);
        RULE(air_dodge_landing_lag);
#undef RULE
        if (r.launch_speed_per_knockback != .03f || r.hitstun_per_knockback != .4f ||
            r.launch_speed_decay != .051f || r.shield_health != 60 || r.air_dodge_speed != 3.1f ||
            r.air_dodge_decay != .9f || r.air_dodge_landing_lag != 10) return false;
        for (auto& e : next.fighters) {
            std::string code;
            if (!(file >> key >> code) || key != "fighter" || code.size() != 2 || next.find(code)) return false;
            e.code = code;
            auto& p = e.stats;
#define STAT(name) if (!field(#name, p.name)) return false
            STAT(walk_accel_mul);
            STAT(walk_accel_base);
            STAT(walk_max_vel);
            STAT(ground_friction);
            STAT(dash_initial_velocity);
            STAT(dash_accel_mul);
            STAT(dash_accel_base);
            STAT(dash_max_velocity);
            STAT(jump_startup_time);
            STAT(jump_h_initial_velocity);
            STAT(jump_v_initial_velocity);
            STAT(ground_to_air_jump_momentum_multiplier);
            STAT(jump_h_max_velocity);
            STAT(hop_v_initial_velocity);
            STAT(air_jump_v_multiplier);
            STAT(air_jump_h_multiplier);
            STAT(gravity);
            STAT(terminal_velocity);
            STAT(air_drift_stick_mul);
            STAT(aerial_drift_base);
            STAT(air_drift_max);
            STAT(aerial_friction);
            STAT(fast_fall_velocity);
            STAT(standing_turn_frames);
            STAT(weight);
            STAT(normal_landing_lag);
            STAT(landingairn_lag);
            STAT(landingairf_lag);
            STAT(landingairb_lag);
            STAT(landingairhi_lag);
            STAT(landingairlw_lag);
#undef STAT
            if (!(file >> key >> p.max_jumps) || key != "max_jumps" || p.max_jumps < 2 || p.max_jumps > 64 ||
                !p.weight || !p.gravity || !p.dash_max_velocity || !p.hop_v_initial_velocity ||
                p.jump_startup_time < 1 || std::trunc(p.jump_startup_time) != p.jump_startup_time) return false;
        }
        if (!(file >> key) || key != "end" || file >> key || !file.eof() || file.bad()) return false;
        *this = next;
        return true;
    }
};

enum class Aerial { Neutral, Forward, Back, Up, Down };
constexpr float landing(const Parameters& p, Aerial side) {
    switch (side) {
    case Aerial::Neutral: return p.landingairn_lag * .5f;
    case Aerial::Forward: return p.landingairf_lag * .5f;
    case Aerial::Back: return p.landingairb_lag * .5f;
    case Aerial::Up: return p.landingairhi_lag * .5f;
    case Aerial::Down: return p.landingairlw_lag * .5f;
    }
    return 0;
}

// Scalar rules only. Preserve fractional lag until the action-state boundary.
// Direction, hit calculation, collision, windows and state transitions come
// from the fighter and stage. Do not infer their values from the fixture.
struct Launch {
    float speed, hitstun;
    static Launch start(const Rules& r, float knockback) {
        return {knockback * r.launch_speed_per_knockback, knockback * r.hitstun_per_knockback};
    }
    void tick(const Rules& r) {
        speed = std::max(0.f, speed - r.launch_speed_decay);
        hitstun = std::max(0.f, hitstun - 1);
    }
};
struct Dodge {
    float speed;
    explicit Dodge(const Rules& r) : speed(r.air_dodge_speed) {}
    void tick(const Rules& r) { speed *= r.air_dodge_decay; }
    float land(const Rules& r) { speed = 0; return r.air_dodge_landing_lag; }
};
struct Jump {
    float vx, vy;
    static Jump takeoff(const Parameters& p, float ground_speed, float stick, bool short_hop) {
        const float carried = ground_speed * p.ground_to_air_jump_momentum_multiplier;
        const float x = carried + stick * p.jump_h_initial_velocity;
        return {std::clamp(x, -p.jump_h_max_velocity, p.jump_h_max_velocity),
                short_hop ? p.hop_v_initial_velocity : p.jump_v_initial_velocity};
    }
};
} // namespace gameplay
