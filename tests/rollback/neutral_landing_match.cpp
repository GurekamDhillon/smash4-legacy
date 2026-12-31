// SPDX-License-Identifier: GPL-3.0-or-later
// Local US v304 pilot. Use separate processes for stock and each pair of
// per-player options. This fixture requires the original private route.
#ifndef S4_NEUTRAL_LANDING
int main() { return 77; }  // skipped in ordinary builds
#else
#include "../../runtime/driver/manual_landing.h"
#include "../../runtime/driver/script.h"
#include "ppc.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace driver;
using U = unsigned;
constexpr U start_tick=3253, ticks=81, branches=15;
constexpr U land[2]={52,35};
Script script;
void require(bool ok,const char* what) {
  if (!ok) {
    std::fprintf(stderr,"failed %s on frame %llu\n",what,(unsigned long long)frame());
    std::exit(3);
  }
}
struct Row {
  landing::Actors pair;
  neutral::History timer;
  Hashes hashes;
  U pictures;
  bool operator==(const Row&) const = default;
};
Row sample() {
  const auto a=landing::observe([](U address)->std::optional<U>{
    const auto* b=ppc::span(address,4,false);
    if (!b) return {};
    return U(b[0])<<24 | U(b[1])<<16 | U(b[2])<<8 | b[3];
  },ppc::RAM_SIZE);
  require(a && (*a)[0].kind==11 && (*a)[1].kind==23,"fighter identity");
  return {*a,neutral::history(),hashes(),pictures()};
}
Row run(U branch,U k,bool predict=false) {
  auto p=script.at(start_tick+k);
  for (U i=0;i<2;i++) {
    auto& pad=p.player[i];
    require(pad.kind==(i?os::PadKind::Pro:os::PadKind::GamePad),"controller");
    pad=os::Pad{pad.kind};
    if (k==0) pad.buttons=os::PAD_X;
    if (branch!=12 && k==land[i]-(branch==11?1u:12u)) pad.buttons=os::PAD_A;
    const bool edge=(branch<8 && k==land[i]-(i?7-branch:branch)) ||
                    (branch==13 && k==land[i]-3);
    if (branch>=13) {
      const auto modes=neutral::history().modes;
      const bool half=modes && (!(*modes)[i] || branch==13);
      if (k==land[i]+(i?8:7)*(half?1:2)) pad.buttons=os::PAD_X;
    }
    const bool held=branch==8 && k>=land[i]-8 && k<=land[i];
    const bool late=branch==9 && k==land[i]+1;
    const bool bypass=branch==11 && k==land[i];
    if ((!predict && (edge || held || late || bypass)) || (predict && k==land[i]))
      pad.buttons |= i?os::PAD_R:os::PAD_L;
  }
  require(step(p)==Step::Done && frame()==start_tick+k+1,"step");
  return sample();
}
void validate(const Row& row,U branch,U k,const std::optional<neutral::Modes>& modes) {
  require(row.timer.modes==modes,"profile restore");
  for (U i=0;i<2;i++) {
    auto& a=row.pair[i];
    const bool manual=modes && (*modes)[i];
    const bool hit=(branch<8 && (i?7-branch:branch)<=6) || branch==13;
    const bool reduced=modes && (!manual || hit);
    if (k==land[i]) {
      require(a.clock==0,"first contact");
      if (branch==11) require(a.status==22 && a.motion==59,"autocancel");
      else if (branch==12) require(a.status==23 && a.motion==58,"empty landing");
      else {
        const U normal=i?0x3fcf684c:0x3fcb2cb3;
        require(a.status==24 && a.motion==109,"landing state");
        require(a.rate==normal+(reduced?0x800000u:0u),"native neutral rate");
      }
    }
    if (branch>=13) {
      const auto action=land[i]+(i?8:7)*(reduced?1:2);
      if (k>=land[i] && k<action) require(a.status==24 && a.motion==109,"premature release");
      if (k==action) require(a.status==10 && a.motion==24,"first actionable jump");
      if (k==action+(i?4:5)) require(a.status==11 && a.motion==26,"takeoff");
      if (k>=action) require(!row.timer.seats[i].duration,"duration survived landing");
    }
    gameplay::LCancelFlash expected{};
    if (branch!=11 && branch!=12 && manual && k>=land[i] && k<land[i]+10) {
      const float amount=.85f*std::min(1.f,(land[i]+10-k)*.25f);
      expected=hit ? gameplay::LCancelFlash{.12f,1,.12f,amount}
                   : gameplay::LCancelFlash{1,.06f,.05f,amount};
    }
    require(row.timer.seats[i].timer.flash()==expected,"feedback");
  }
}
} // namespace

int main(int argc,char** argv) {
  if (argc!=5) return 2;
  const bool vanilla=std::string_view(argv[4])=="stock";
  const auto modes=neutral::parse(argv[4]);
  if (!modes && !vanilla) return 2;
  std::string why;
  require(script.read(argv[2],why) && script.id==0x38B97129C0872D9CULL,"route");
  os::Options opt{};
  opt.game=argv[3];
  opt.legacy_profile=!vanilla;
  require(start(argv[1],opt),"boot");
  if (modes) require(neutral::enable(*modes),"enable");
  require(!neutral::enable({true,true}),"no double enable or Vanilla activation");
  for (U i=0;i<start_tick;i++) require(step(script.at(i))==Step::Done,"approach");
  capture_window_start();
  const auto first=sample();
  static Row expected[branches][ticks];
  U corrections=0, changed=0;
  for (U pass=0;pass<2;pass++) for (U seq=0;seq<branches;seq++) {
    U branch=pass?branches-1-seq:seq;
    require(restore(start_tick) && sample()==first,"reset");
    for (U k=0;k<ticks;k++) {
      // Include snapshots with a live landing decision on each seat.
      if (k==32 || k==40 || k==49 || k==57) capture();
      const auto row=run(branch,k);
      validate(row,branch,k,modes);
      if (pass) require(row==expected[branch][k],"reverse order");
      else expected[branch][k]=row;
    }
    for (U at:{57u,49u,40u,32u}) {
      auto reset=[&]{
        require(restore(start_tick+at) && sample()==expected[branch][at-1],"restore history");
      };
      reset();
      bool different=false;
      for (U k=at;k<at+7;k++) different |= run(branch,k,true)!=expected[branch][k];
      changed+=different;
      reset();
      for (U k=at;k<at+7;k++) {
        require(run(branch,k)==expected[branch][k],"replay difference");
        ++corrections;
      }
    }
  }
  require(changed>0,"wrong prediction control");
  std::printf("verified %s %u branches %u corrected steps %u distinct predictions\n",
              argv[4],branches,corrections,changed);
}
#endif
