// SPDX-License-Identifier: GPL-3.0-or-later
// Value-owned checkpoint for a single body action and one concurrent article.
// The resolver supplies eligibility, script ticks, contact, and lifetime.
#pragma once
#include <cstdint>
#include <optional>
namespace gameplay {
class SpecialCallbacks {
public:
    enum class Phase { Idle, Holding, Released, Recovered, Interrupted };
    struct Spawn {
        int owner;
        unsigned variant;
        bool airborne;
        constexpr bool operator==(const Spawn&) const=default;
    };
    struct Pulse { bool spawned=false, recovered=false; };
    constexpr Phase phase() const {return state;}
    constexpr bool in_air() const {return airborne;}
    constexpr unsigned age() const {return script;}
    constexpr unsigned charge_ticks() const {return held;}
    constexpr std::optional<Spawn> article() const {return active;}
    constexpr bool start(int seat,bool air) {
        if(state!=Phase::Idle || seat<0 || seat>1)return false;
        owner=seat;airborne=air;state=Phase::Holding;
        return true;
    }
    constexpr bool charge() {
        if(state!=Phase::Holding || held==UINT32_MAX)return false;
        ++held;
        return true;
    }
    // Generation 0 means a body-only move. The owner of a spawned article
    // remains stable until an explicit retirement or contact callback.
    constexpr bool release(unsigned actionable,unsigned generation,unsigned variant) {
        if(state!=Phase::Holding || actionable<2 || generation>=actionable)return false;
        ready=actionable; spawn=generation; kind=variant; state=Phase::Released;
        return true;
    }
    constexpr bool interrupt() {
        if(state!=Phase::Holding && state!=Phase::Released)return false;
        state=Phase::Interrupted;
        return true;
    }
    constexpr Pulse script_tick() {
        if(state!=Phase::Released)return {};
        ++script;
        if(script==spawn)active=Spawn{owner,kind,airborne};
        if(script==ready)state=Phase::Recovered;
        return {script==spawn,script==ready};
    }
    constexpr bool retire(Spawn token) {
        if(!active || *active!=token)return false;
        active.reset();
        return true;
    }
    constexpr bool hit(Spawn token,int victim) {
        return victim==1-owner && retire(token);
    }
private:
    Phase state=Phase::Idle;
    int owner=-1;
    unsigned held=0,script=0,ready=0,spawn=0,kind=0;
    bool airborne=false;
    std::optional<Spawn> active{};
};
}
