// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -Iruntime/ppc -ffp-contract=off tests/host/fighter_motion.cpp -o build/motion-test
// Synthetic restored world and match clock, real binding, feedback and Legacy adapter.
#include "../../host/fighter_motion.h"
#include "../../host/landing_feedback.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#test); std::exit(1); } } while (0)
namespace {
using namespace host;

// Drive the same collector, seat binding and checkpoint handoff as DriverMatch,
// without bringing up a renderer, session transport or a title.
struct Timeline {
    int tick=1;
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    struct Checkpoint { FighterOwners owners{}; gameplay::Controls controls{}; };
    std::array<Checkpoint,4> history{};
    int confirmed() const { return 0; }

    template<class Resolve, class Read, class Apply>
    bool advance_with_fighters(const os::Pad*, std::nullptr_t, std::nullptr_t,
                               LandingFeedback<Timeline>& feedback, const FighterSeats& seats,
                               Resolve resolve, Read read, Apply apply, std::nullptr_t) {
        const auto now=resolve(tick);
        if (!now) return false;
        auto prior=history[tick-1];
        auto events=[&](int n,const driver::Pads& p)->std::optional<gameplay::Events> {
            const auto callbacks=read(n,p);
            if (!callbacks) return {};
            const auto bound=bind_fighters(seats,*now,*callbacks,prior.owners);
            if (!bound) return {};
            return bound->events;
        };
        auto commit=[&](int n,const gameplay::Controls& controls,const gameplay::Effects& effects,
                        uint32_t& digest) {
            if (!apply(n,controls,*now,effects,digest)) return false;
            history[n]={*now,controls};
            return true;
        };
        uint32_t digest=0;
        return feedback.prepare(tick,pads,prior.controls,events,commit,digest);
    }
};

enum class Fault { None, NoVisit, NoSelf, WideMask, Disabled, Missing, StaleOwner, StaleTime,
                   AfterStep, Suppression, Nonfinite, OldPass, OldVisit, Torn };

void exercise() {
    Timeline timeline;
    gameplay::RuntimeAdapter adapter;
    gameplay::MatchSetup setup{};
    setup.rules.air_dodge_speed=3;
    for (auto& player:setup.players) {
        player.flick=.75f;
        auto& stats=player.stats;
        stats.air_drift_max=stats.terminal_velocity=1;
        stats.fast_fall_velocity=2;
        stats.aerial_friction=stats.gravity=.125f;
        stats.aerial_drift_base=stats.air_drift_stick_mul=.25f;
    }
    CHECK(adapter.start(mu_net::SessionDescriptor{},setup));
    LandingFeedback feedback{adapter,timeline};
    const FighterSeats seats{{{5,3},{2,3}}};
    const FighterOwners initial{FighterKey{seats[0],0},FighterKey{seats[1],91}};
    auto world=initial;
    auto entry=[&](int, uint32_t id) {
        const auto& key=world[id==seats[1].entry];
        return FighterEntry{id,key->handle};
    };
    auto registry=[&](int,uint32_t h){ return world[h!=world[0]->handle]; };

    bool correction=false;
    Fault fault=Fault::None;
    unsigned commits=0;
    MotionVisit predictedAction{};
    MotionComponents predictedEnergy{};
    auto actions=[&](MotionRead req,const driver::Pads& pads)->std::optional<MotionVisits> {
        CHECK(req.frame==timeline.tick && &pads==&timeline.pads);
        MotionVisits visits{};
        for (unsigned seat=0;seat<2;++seat) {
            auto& v=visits[seat^unsigned(correction)].emplace();
            v.read=req;
            v.actor.key=*world[seat];
            v.actor.event.present=true;
            v.actor.event.new_stock=seat==0 && req.frame==3 && !correction;
            v.actor.event.drift_limit=1.f;
            v.actor.event.fall={{99.f,5,false}};
            v.self=0x81;
            if (!seat) continue;
            if (!correction && req.frame==2) predictedAction=v;
            if (fault==Fault::NoSelf) v.self.reset();
            if (fault==Fault::WideMask) v.self=0x181;
            if (fault==Fault::Disabled) v.self=0x84;
            if (fault==Fault::OldVisit) v=predictedAction;
        }
        if (fault==Fault::NoVisit) visits[1^unsigned(correction)].reset();
        return visits;
    };
    auto kinetics=[&](MotionRead req,const FighterKey& actor)->std::optional<MotionComponents> {
        const bool second=actor==*world[1];
        CHECK(second || actor==*world[0]);
        MotionComponents row{req.pass,{actor,req.frame,false,0x83},true};
        auto& data=row.sample;
        data.component[7]={second?-.25f:.25f, -.125f};
        data.component[1]={15,20}; // independent contribution outside the self mask
        data.component[0]={0,second?-.25f:0};
        if (correction) {
            data.component[7].x*=-1;
            data.component[0].y-=.125f;
        }
        if (!second) return row;
        if (!correction && req.frame==2) predictedEnergy=row;
        switch(fault) {
        case Fault::Missing: return {};
        case Fault::StaleOwner: ++data.owner.handle; break;
        case Fault::StaleTime: --data.frame; break;
        case Fault::AfterStep: row.before_acceleration=false; break;
        case Fault::Suppression: data.suppressed=true; break;
        case Fault::Nonfinite: data.component[1].x=std::numeric_limits<float>::infinity(); break;
        case Fault::OldPass: return predictedEnergy;
        case Fault::Torn: ++world[1]->handle; break;
        default: break;
        }
        return row;
    };
    auto apply=[&](int,const gameplay::Controls&,const FighterOwners& owners,
                   const gameplay::Effects& effects,uint32_t&) {
        CHECK(owners==world);
        ++commits;
        for (unsigned seat=0;seat<2;++seat) {
            const auto& out=effects[seat];
            CHECK(out.fall && !out.fall->entered);
            CHECK(out.fall->vertical==(seat?-.5f:-.25f)-(correction?.125f:0));
            CHECK(out.drift_acceleration==(bool(seat)!=correction?.125f:-.125f));
        }
        return true;
    };
    FighterMotion collector{actions,kinetics};
    const FighterBinding binding{seats,entry,registry,collector,apply};
    auto advance=[&](int n) {
        timeline.tick=n;
        return binding.advance(timeline,nullptr,nullptr,nullptr,feedback);
    };
    CHECK(advance(1) && advance(2));
    ++world[0]->handle;
    CHECK(advance(3) && commits==3);
    const auto discarded=adapter.picture();
    gameplay::RuntimeAdapter::Tints tints{};
    // Re-read the restored two-seat world. Keep frame 3 intact until all
    // reads for the replacement pass at frame 2 have succeeded.
    world=timeline.history[1].owners;
    correction=true;
    for (auto f:{Fault::NoVisit,Fault::NoSelf,Fault::WideMask,Fault::Disabled,Fault::Missing,
                 Fault::StaleOwner,Fault::StaleTime,Fault::AfterStep,Fault::Suppression,
                 Fault::Nonfinite,Fault::OldPass,Fault::OldVisit,Fault::Torn}) {
        fault=f;
        CHECK(!advance(2) && commits==3 && adapter.frame()==3);
        CHECK(adapter.tints(discarded,tints) && adapter.picture().id==discarded.id);
        world=timeline.history[1].owners;
    }
    fault=Fault::None;
    CHECK(advance(2) && adapter.frame()==2 && !adapter.tints(discarded,tints));
    CHECK(advance(3) && commits==5 && !adapter.tints(discarded,tints));
    CHECK(timeline.history[3].owners==initial);
}
}
int main() {
    exercise();
    std::puts("PASS paired motion predictions, 13 rejected replacements, corrected two-seat replay");
}
