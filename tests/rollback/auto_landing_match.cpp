// SPDX-License-Identifier: GPL-3.0-or-later
// Usage: auto_landing_match IMAGE PADS GAME stock|0,10|10,0
// US v304, private recorded match. A script with other owners must fail.
#include "../../runtime/driver/script.h"
#include "../../runtime/driver/landing_reader.h"
#include "ppc.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string_view>
using namespace driver;
using namespace driver::landing;
namespace {
constexpr unsigned base = 3253, length = 76;
constexpr unsigned hit[] = {25,17}, fall[] = {28,20};
static Script script;

void check(bool ok, const char* msg) {
  if (!ok) {
    std::fprintf(stderr,"FAIL %llu %s\n",(unsigned long long)frame(),msg);
    std::exit(3);
  }
}
struct Event {
  Actors pair;
  Hashes hash;
  History filter;
  uint32_t pictures;
  bool operator==(const Event&) const = default;
};
Event sample() {
  auto a = observe([](uint32_t addr)->std::optional<uint32_t> {
    const auto* b=ppc::span(addr,4,false);
    if (!b) return {};
    return unsigned(b[0])<<24 | unsigned(b[1])<<16 | unsigned(b[2])<<8 | b[3];
  },ppc::RAM_SIZE);
  check(a && (*a)[0].kind==11 && (*a)[1].kind==23,"owners");
  return {*a,hashes(),history(),pictures()};
}
struct Branch {
  bool fast, shortened;
  int lead;
  unsigned contact(unsigned i) const { return fast ? (i?26:38) : (i?35:52); }
  unsigned action(unsigned i) const { return contact(i) + (shortened ? (i?8:7) : (i?16:14)); }
  Event tick(unsigned t, bool predict=false) const {
    auto p=script.at(base+t);
    for (unsigned i=0;i<2;++i) {
      auto& pad=p.player[i];
      pad=os::Pad{pad.kind};
      if (!t) pad.buttons=os::PAD_X;
      if (t==hit[i]) pad.buttons=os::PAD_A;
      if (t==fall[i] && fast && !predict) pad.left_y=-1;
      if (lead>=0 && t==action(i)-unsigned(lead) && !predict) pad.buttons=os::PAD_X;
    }
    check(frame()==base+t && step(p)==Step::Done,"tick");
    return sample();
  }
};
} // namespace

int main(int argc,char** argv) {
  if (argc!=5) return 2;
  const std::string_view mode=argv[4];
  const bool stock=mode=="stock";
  if (!stock && mode!="0,10" && mode!="10,0") return 2;
  const auto windows=parse(mode).value_or(Windows{10,10});
  os::Options opt{};
  opt.game=argv[3];
  opt.legacy_profile=opt.legacy_auto_landing=!stock;
  std::string why;
  check(script.read(argv[2],why) && script.id==0x38B97129C0872D9CULL,"controls");
  check(start(argv[1],opt),"boot");
  check(enable(windows)==!stock && !enable(windows),"profile");
  for (unsigned t=0;t<base;++t) check(step(script.at(t))==Step::Done,"warmup");
  capture_window_start();
  unsigned corrections=0;
  for (bool fast : {false,true}) {
    for (int lead : {-1,0,1,5}) {
      const Branch b{fast,!stock,lead};
      check(restore(base),"branch");
      std::array<Event,length> expected;
      for (unsigned k=0;k<length;++k) {
        // Separate checkpoints for the down edges and next action.
        if (k==19 || k==27 || k==b.action(1)-6 || k==b.action(0)-6) capture();
        const auto e=expected[k]=b.tick(k);
        for (unsigned i=0;i<2;++i) {
          const auto& a=e.pair[i];
          const bool jump=lead>=0 && unsigned(lead)<=windows[i];
          if (k==(i?4:5)) check(a.status==11 && a.motion==26,"hop");
          if (k>=hit[i] && k<b.contact(i)) check(a.status==52 && a.motion==104,"aerial");
          if (k>=b.contact(i) && k<b.action(i)) {
            check(a.status==24 && a.motion==109,"landing");
            check(a.rate==(stock?(i?0x3fcf684cu:0x3fcb2cb3u):(i?0x404f684cu:0x404b2cb3u)),"rate");
            if (k==b.contact(i)) check(!a.clock,"first contact");
          }
          if (k==b.action(i)) check((a.status==10 && a.motion==24)==jump,"first squat");
          if (k==b.action(i)+(i?4:5)) check((a.status==11 && a.motion==26)==jump,"takeoff");
        }
        std::printf("row %u %d %u %u %u %u %u %u %016llx %016llx %016llx %016llx\n",
          unsigned(fast),lead,k,e.pair[0].status,e.pair[0].motion,e.pair[1].status,e.pair[1].motion,e.pictures,
          (unsigned long long)e.hash.memory,(unsigned long long)e.hash.threads,
          (unsigned long long)e.hash.drawn,(unsigned long long)e.hash.heard);
      }
      for (const auto from : {b.action(0)-6,b.action(1)-6,27u,19u}) {
        check(restore(base+from),"checkpoint");
        bool diverged=false;
        for (unsigned k=from;k<from+7;k++) diverged |= !(b.tick(k,true)==expected[k]);
        if ((fast && (from==19 || from==27)) || (lead==0 && from>=28))
          check(diverged,"missing prediction difference");
        check(restore(base+from),"corrected checkpoint");
        for (unsigned k=from;k<from+7;k++) check(b.tick(k)==expected[k],"replay");
        corrections+=diverged;
      }
      std::fflush(stdout);
    }
  }
  std::printf("COMPLETE %s 608 forward 224 replay %u divergent predictions\n",argv[4],corrections);
}
