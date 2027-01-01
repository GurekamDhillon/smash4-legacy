// SPDX-License-Identifier: GPL-3.0-or-later
// Offline v304 neutral aerial trial, limited to two observed fighter kinds.
#pragma once
#include "landing_reader.h"
#include "../../game/l_cancel.h"

namespace driver::neutral {
using Modes = std::array<bool,PLAYERS>;  // true means manual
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
template<class Read>
std::optional<Pair> bind(Read read, uint32_t limit) {
  const auto actors=landing::observe(read,limit);
  if (!actors) return {};
  auto field=[&](uint32_t p, uint32_t add=0) {
    if (p<0x10000000u || (p&3) || uint64_t(p)+add+4>limit) return 0u;
    return read(p+add).value_or(0u);
  };
  const auto root=field(0x102f7024);
  // Manager capacity may be eight even in a two-player match.
  Pair result{};
  for (unsigned i=0;i<PLAYERS;i++) {
    const auto& a=(*actors)[i];
    const auto object=field(field(root,36+4*i),0xdc0);
    const auto acc=field(object,12), work=field(acc,0x28);
    if (!acc || field(work)!=0x1013affc || field(work,0x1c)!=acc ||
        field(acc,0x726c)!=work) return {};
    result[i]={a.handle,a.kind,work,field(acc,32),field(acc,0x44)};
    if (!result[i].status || !result[i].motion) return {};
  }
  if (result[0].work==result[1].work || result[0].status==result[1].status ||
      result[0].motion==result[1].motion) return {};
  return result;
}

struct Seat {
  Binding owner{};
  gameplay::LCancel timer{};
  // The title reads the base duration again every tick to decide when
  // another action can start. Carry the decision through this landing.
  uint32_t duration{};
  bool operator==(const Seat&) const = default;
};
struct History {
  std::optional<Modes> modes;
  std::array<Seat,PLAYERS> seats{};
  bool operator==(const History&) const = default;
  // The offline driver has no verified hitlag reader yet. Only a caller
  // with a same-tick observation should supply a freeze for either seat.
  void push(const std::optional<Pair>& pair,const Pads& pads,const Hitlag& hitlag={}) {
    if (!modes) { seats={}; return; }
    for (int i=0;i<PLAYERS;i++) {
      auto& seat=seats[i];
      if (!pair) {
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
        seat.duration=0;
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
  void flag(bool enabled, uint32_t state, uint32_t motion) {
    stage=(stage==Open && enabled && state==52 && motion==104) ? Gate : Finished;
  }
  void committed(uint32_t before,uint32_t after,uint32_t stored,uint32_t motion) {
    stage=(stage==Gate && before==52 && after==24 && stored==24 && motion==104)
          ? Commit : Finished;
  }
  void attack(uint32_t id,uint32_t state,uint32_t motion) {
    stage=(stage==Commit && id==104 && state==24 && motion==104) ? Attack : Finished;
  }
  void lag(Seat& seat,uint32_t state,uint32_t motion,double& value) {
    const bool ready=stage==Attack;
    stage=Finished;
    const auto kind=seat.owner.kind;
    if (state!=24 || !((kind==11 && value==14.) || (kind==23 && value==16.))) return;
    if (motion==109 && seat.duration) {
      value=seat.duration;
      return;
    }
    if (!ready || motion!=104) return;
    gameplay::Parameters p{};
    p.landingairn_lag=float(value);
    value=seat.timer.land(p,gameplay::Aerial::Neutral);
    seat.duration=uint32_t(value);
  }
};

#ifdef S4_NEUTRAL_LANDING
bool enable(Modes modes);
History history();
#endif
} // namespace driver::neutral
