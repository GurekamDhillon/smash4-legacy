// SPDX-License-Identifier: GPL-3.0-or-later
// Offline v304 landing trial, limited to two observed fighter kinds.
#pragma once
#include "landing_reader.h"
#include "landing_routes.h"
#include "../../game/l_cancel.h"

namespace driver::neutral {
using Modes = std::array<bool,PLAYERS>;  // true means manual
enum class Scope { Neutral, AllAerials };
using Hitlag = std::array<bool,PLAYERS>; // observed on this tick, in seat order
inline std::optional<Modes> parse(std::string_view s) {
  if (s=="auto,auto") return Modes{false,false};
  if (s=="auto,manual") return Modes{false,true};
  if (s=="manual,auto") return Modes{true,false};
  if (s=="manual,manual") return Modes{true,true};
  return {};
}
struct Binding {
  uint32_t handle{}, kind{}, work{}, status{}, motion{};
  bool operator==(const Binding&) const = default;
};
using Pair = std::array<Binding,PLAYERS>;

// Begin with the same fully checked registry as the jump pilot.
// Also confirm the work table, its owner and both module links.
template<bool AllowVacancy,class Read>
std::optional<Pair> bindings(Read& read, uint32_t limit) {
  const auto slots=landing::detail::slots<AllowVacancy>(read,limit);
  if (!slots) return {};
  auto field=[&](uint32_t p, uint32_t add=0) {
    if (p<0x10000000u || (p&3) || uint64_t(p)+add+4>limit) return 0u;
    return read(p+add).value_or(0u);
  };
  Pair result{};
  for (unsigned i=0;i<PLAYERS;i++) {
    const auto& slot=(*slots)[i];
    const auto acc=slot.accessor;
    if (!acc) continue;
    const auto work=field(acc,0x28);
    if (field(work)!=0x1013affc || field(work,0x1c)!=acc ||
        field(acc,0x726c)!=work) return {};
    result[i]={slot.actor.handle,slot.actor.kind,work,slot.status,slot.motion};
  }
  if (result[0].work==result[1].work || result[0].status==result[1].status ||
      result[0].motion==result[1].motion) return {};
  return result;
}

template<class Read>
std::optional<Pair> bind(Read read, uint32_t limit) {
  return bindings<false>(read,limit);
}
// In the partial manual landing view a null work pointer denotes
// an empty seat. Zero is a valid fighter handle for a bound seat.
template<class Read>
std::optional<Pair> bind_active(Read read, uint32_t limit) {
  return bindings<true>(read,limit);
}

struct Seat {
  Binding owner{};
  gameplay::LCancel timer{};
  // The title reads the base duration again every tick to decide when
  // another action can start. Carry the decision through this landing.
  uint32_t duration{};
  uint32_t selector{};
  void clear_landing() { duration=selector=0; }
  bool operator==(const Seat&) const = default;
};
struct History {
  std::optional<Modes> modes;
  std::array<Seat,PLAYERS> seats{};
  Scope scope=Scope::Neutral;
  bool operator==(const History&) const = default;
  // The offline driver has no verified hitlag reader yet. Only a caller
  // with a same-tick observation should supply a freeze for either seat.
  void push(const std::optional<Pair>& pair,const Pads& pads,const Hitlag& hitlag={}) {
    if (!modes) { seats={}; return; }
    for (int i=0;i<PLAYERS;i++) {
      auto& seat=seats[i];
      if (!pair || !(*pair)[i].work) {
        // Even during a registry gap, track held shoulders without
        // allowing the unowned tick to start a landing window.
        seat={};
        seat.timer.push(pads.player[i]);
        seat.timer.clear_fighter();
        continue;
      }
      const auto& owner=(*pair)[i];
      if (seat.owner!=owner) {
        seat.owner=owner;
        seat.clear_landing();
        seat.timer.clear_fighter();
      }
      seat.timer.configure((*modes)[i]);
      seat.timer.push(pads.player[i],hitlag[i]);
    }
  }
};

// This state expires every tick. Require a fresh gate, status commit,
// attack identity and base lag from the same fighter, in that order.
struct Contact {
  enum Stage { Open, Gate, Commit, Attack, Finished };
  Stage stage=Open;
  uint32_t attack_motion{};
  void flag(bool enabled, uint32_t state, uint32_t motion, Scope scope=Scope::Neutral) {
    const bool supported=motion==104 || (scope==Scope::AllAerials && motion>=105 && motion<=108);
    stage=(stage==Open && enabled && state==52 && supported) ? Gate : Finished;
    if (stage==Gate) attack_motion=motion;
  }
  void committed(uint32_t before,uint32_t after,uint32_t stored,uint32_t motion) {
    stage=(stage==Gate && before==52 && after==24 && stored==24 && motion==attack_motion)
          ? Commit : Finished;
  }
  void attack(uint32_t id,uint32_t state,uint32_t motion) {
    stage=(stage==Commit && id==attack_motion && state==24 && motion==attack_motion) ? Attack : Finished;
  }
  void lag(Seat& seat,uint32_t state,uint32_t motion,double& value,uint32_t key=neutral_lag) {
    const bool ready=stage==Attack;
    stage=Finished;
    const auto kind=seat.owner.kind;
    if (state!=24 || !seat.owner.work || key<neutral_lag || key-neutral_lag>=std::size(routes)) return;
    const auto& route=routes[key-neutral_lag];
    if (route.selector!=key || !((kind==11 && value==route.first_lag) ||
                                (kind==23 && value==route.second_lag))) return;
    if (motion==route.landing && seat.selector==key && seat.duration) {
      value=seat.duration;
      return;
    }
    if (!ready || motion!=route.attack || attack_motion!=route.attack) return;
    gameplay::Parameters p{};
    p.*route.field=float(value);
    value=seat.timer.land(p,route.side);
    seat.duration=uint32_t(value);
    seat.selector=key;
  }
};

#ifdef S4_NEUTRAL_LANDING
bool enable(Modes modes,Scope scope=Scope::Neutral);
History history();
#endif
} // namespace driver::neutral
