// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "fighter_kinetics.h"

namespace host {
// A restored frame can be collected repeatedly with identical owner handles.
// The pass is local to this reader, never part of guest state or the net digest.
// Both producers stamp the observations when sampled, never at dequeue time.
struct MotionRead {
    int frame = -1;
    uint64_t pass = 0;
    bool operator==(const MotionRead&) const = default;
};

struct MotionVisit {
    MotionRead read{};
    FighterCallback actor{};
    // Keep the resolver's width until validation. Null means unclassified.
    std::optional<uint32_t> self{};
};
using MotionVisits = std::array<std::optional<MotionVisit>,driver::PLAYERS>;

struct MotionComponents {
    uint64_t pass = 0;
    KineticSample sample{};
    // A post-step sample can describe the correct actor and frame but would
    // apply gravity or acceleration twice if it were consumed by the adapter.
    bool before_acceleration = false;
};

// Use as FighterBinding's collect hook for one match. Both readers borrow
// the current restored simulation. The action reader returns visits in
// callback order. The kinetic reader looks up the full actor key, independently
// observes its owner, frame and enabled slots, and returns them by value.
// FighterBinding checks entry/registry stability and DriverMatch rejects
// missing, duplicate or replaced actors before applying any seat's effects.
template<class Actions, class Kinetics>
class FighterMotion {
    Actions& actions;
    Kinetics& kinetics;
    uint64_t pass = 0;
public:
    FighterMotion(Actions& a, Kinetics& k) : actions(a), kinetics(k) {}
    FighterMotion(const FighterMotion&) = delete;
    FighterMotion& operator=(const FighterMotion&) = delete;

    [[nodiscard]] std::optional<FighterCallbacks> operator()(int frame, const driver::Pads& pads) {
        if (frame<1 || pass==UINT64_MAX) return {};
        const MotionRead request{frame,++pass};
        const std::optional<MotionVisits> visits=actions(request,pads);
        if (!visits) return {};
        FighterCallbacks result{};
        for (size_t i=0; i<visits->size(); ++i) {
            const auto& visit=(*visits)[i];
            if (!visit) continue;
            if (visit->read!=request || !visit->actor.event.present ||
                !visit->self || *visit->self>UINT8_MAX) return {};
            const std::optional<MotionComponents> row=kinetics(request,visit->actor.key);
            if (!row || row->pass!=request.pass || !row->before_acceleration) return {};
            // Invalid enabled slots must not hide behind the self mask.
            const auto& sample=row->sample;
            for (size_t j=0; j<sample.component.size(); ++j) {
                const auto& v=sample.component[j];
                if ((sample.enabled & (1u<<j)) && (!std::isfinite(v.x) || !std::isfinite(v.y)))
                    return {};
            }
            auto& cb=result[i].emplace(visit->actor);
            if (!bind_self_motion(cb,frame,sample,static_cast<uint8_t>(*visit->self))) return {};
        }
        return result;
    }
};
} // namespace host
