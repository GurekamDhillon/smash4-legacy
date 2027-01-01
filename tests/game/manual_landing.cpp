// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -O2 -ffp-contract=off -I runtime/ppc tests/game/manual_landing.cpp -o manual_landing
// Synthetic module links, input edges and copied histories. No guest or renderer.
#include "../../runtime/driver/manual_landing.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace {
using namespace driver::neutral;
using driver::Pads;
using Ram = std::map<uint32_t,uint32_t>;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"check failed at line %d\n",__LINE__); std::exit(1); } } while(false)

constexpr uint32_t root=0x11000000, registry=0x12000000, pool=0x13000000;
constexpr uint32_t limit=0x20000000, first=pool+0x76b0+560;
constexpr Pair owners{{{0x10017,11,0x15000000,0x14000000,0x14000400},
                       {0,23,0x15001000,0x14001000,0x14001400}}};

Ram world() {
  // Two live entries in the eight-slot manager. Reverse registry order
  // so that an implementation indexing the pool by controller cannot pass.
  Ram m{{0x102f7024,root},{root+24,8},{0x1035184c,root+1000},
        {root+1000,registry},{registry,pool},{registry+8,2}};
  for (unsigned i=0;i<2;++i) {
    const auto e=root+0x10000+i*0x10000, b=pool+(1-i)*0x76b0, a=b+560;
    const auto [handle,kind,w,r,q]=owners[i];
    m[root+36+4*i]=e;
    m[e+12]=m[e+0xdb4]=1; m[e+0xdc0]=b;
    m[b]=m[a]=handle; m[b+4]=kind; m[b+8]=i; m[b+12]=a;
    m[b+28]=0x400; m[b+36]=0x10126c98;
    m[a+32]=m[a+29284]=r; m[r]=0x1012d42c; m[r+156]=a; m[r+160]=52u<<16;
    m[a+0x44]=m[a+0x727c]=q; m[q]=0x1012ccec; m[q+4]=a;
    m[q+0x38]=104; m[q+0x3c]=m[q+0x40]=m[q+0x44]=0; m[q+0x48]=0x3f800000;
    m[a+0x28]=m[a+0x726c]=w; m[w]=0x1013affc; m[w+0x1c]=a;
  }
  return m;
}

auto resolve(const Ram& m) {
  return driver::neutral::bind([&](uint32_t addr)->std::optional<uint32_t>{
    CHECK(addr>=0x10000000 && addr<=limit-4 && !(addr&3));
    if (auto p=m.find(addr);p!=m.end()) return p->second;
    return {};
  },limit);
}

void ownership() {
  const auto m=world();
  CHECK(resolve(m)==owners);
  for (const auto& entry:m) {
    auto bad=m;
    bad.erase(entry.first);
    CHECK(!resolve(bad));
  }
  for (uint32_t k:{root+24,first+0x28,first+0x726c,owners[0].work,owners[0].work+0x1c}) {
    auto bad=m;
    bad[k]=0xffffffffu;
    CHECK(!resolve(bad));
  }
  auto bad=m;
  bad[first+0x28]=bad[first+0x726c]=owners[1].work;
  CHECK(!resolve(bad));
}

Pads input(uint32_t one=0,uint32_t two=0) {
  return Pads{{{os::PadKind::GamePad,one},{os::PadKind::Pro,two}}};
}

double land(Seat& seat,double value) {
  Contact c;
  c.flag(true,52,104);
  c.committed(52,24,24,104);
  c.attack(104,24,104);
  c.lag(seat,24,104,value);
  const auto done=seat;
  double again=seat.owner.kind==11?14.:16.;
  c.lag(seat,24,104,again);
  CHECK(again==(seat.owner.kind==11?14.:16.) && seat==done);
  return value;
}

void order() {
  History h;
  h.modes=Modes{true,true};
  h.push(owners,input(os::PAD_L,os::PAD_R));
  std::array<int,4> seq{0,1,2,3};
  do {
    Seat seat=h.seats[0];
    double value=14;
    Contact c;
    for (auto event:seq) {
      if (event==0) c.flag(true,52,104);
      if (event==1) c.committed(52,24,24,104);
      if (event==2) c.attack(104,24,104);
      if (event==3) c.lag(seat,24,104,value);
    }
    bool valid=std::is_sorted(seq.begin(),seq.end());
    CHECK(value==(valid?7:14));
    CHECK(valid ? seat.timer.flash().g==1 && seat.timer.flash().amount>0 : seat==h.seats[0]);
  } while (std::next_permutation(seq.begin(),seq.end()));

  for (int fault=0;fault<17;++fault) {
    Contact c;
    Seat seat=h.seats[0];
    if (fault==12) seat.owner.kind=3;
    const auto before=seat;
    double value=fault==13?16:14;
    c.flag(fault!=0,fault==1?24:52,fault==2?105:104);
    if (fault==14) c.flag(true,52,104);
    c.committed(fault==3?11:52,fault==4?22:24,fault==5?23:24,fault==6?109:104);
    if (fault==15) c.committed(52,24,24,104);
    c.attack(fault==7?105:104,fault==8?52:24,fault==9?105:104);
    if (fault==16) c.attack(104,24,104);
    c.lag(seat,fault==10?52:24,fault==11?109:104,value);
    CHECK(value==(fault==13?16:14) && seat==before);
    value=14;
    c.lag(seat,24,104,value);
    CHECK(value==14 && seat==before);
  }
}

void timing() {
  for (bool one:{false,true}) for (bool two:{false,true}) {
    const Modes modes{one,two};
    for (unsigned age=0;age<=8;++age) {
      History h;
      h.modes=modes;
      for (unsigned k=0;k<=8;++k)
        h.push(owners,input(k==8-age?unsigned(os::PAD_L):0u,k==age?unsigned(os::PAD_R):0u));
      const auto saved=h;
      for (unsigned i=0;i<2;++i) {
        const auto opposite=h.seats[1-i];
        const auto success=(i?8-age:age)<7;
        auto& seat=h.seats[i];
        const double lag=i?16:14;
        CHECK(land(seat,lag)==(!modes[i] || success?lag/2:lag));
        CHECK(h.seats[1-i]==opposite);
        const auto flash=seat.timer.flash();
        if (!modes[i]) CHECK(flash==gameplay::LCancelFlash{});
        else CHECK(flash.amount==.85f && (success?flash.g==1 && flash.r<1:flash.r==1 && flash.g<1));
      }
      const auto landed=h;
      for (unsigned k=1;k<=10;++k) {
        h.push(owners,input());
        for (unsigned i=0;i<2;++i)
          CHECK(h.seats[i].timer.flash().amount==(modes[i]?.85f*std::min(1.f,(10-k)*.25f):0.f));
      }
      const auto ended=h;
      h=saved;
      land(h.seats[1],16);
      land(h.seats[0],14);
      CHECK(h==landed);
      for (unsigned k=0;k<10;++k) h.push(owners,input());
      CHECK(h==ended);
    }
  }
}

void interrupted_ownership() {
  for (unsigned i=0;i<2;++i) for (bool gap:{false,true}) {
    History h;
    h.modes=Modes{true,true};
    auto held=input();
    held.player[i].buttons=os::PAD_R;
    const double lag=i?16.:14.;
    h.push(owners,held);
    CHECK(land(h.seats[i],lag)==lag/2);
    auto next=owners;
    ++next[i].handle;
    if (gap) h.push(std::nullopt,held);
    auto before=h;
    auto replay=[&](bool release) {
      h.push(next,release?input():held);
      CHECK(!h.seats[i].duration && !h.seats[i].timer.flash().amount);
      for (int k=1;k<7;++k) h.push(next,held);
      CHECK(land(h.seats[i],lag)==(release?lag/2:lag));
      constexpr gameplay::LCancelFlash hit{.12f,1.f,.12f,.85f};
      constexpr gameplay::LCancelFlash miss{1.f,.06f,.05f,.85f};
      CHECK(h.seats[i].timer.flash()==(release?hit:miss));
    };
    replay(false);
    auto miss=h;
    h=before;
    replay(true);
    h=before;
    replay(false);
    CHECK(h==miss);
    if (gap) {
      // An unowned press cannot be inherited. A release in the gap
      // still arms a real edge on the first frame with a valid owner.
      h.push(std::nullopt,input());
      h.push(std::nullopt,held);
      h.push(owners,held);
      CHECK(land(h.seats[i],lag)==lag);
      h.push(std::nullopt,input());
      h.push(owners,held);
      CHECK(land(h.seats[i],lag)==lag/2);
    }
  }
}

void hitlag_edges() {
  constexpr gameplay::LCancelFlash hit{.12f,1.f,.12f,.85f};
  constexpr gameplay::LCancelFlash miss{1.f,.06f,.05f,.85f};
  const auto both=input(os::PAD_L,os::PAD_R);
  for (unsigned i=0;i<2;++i) {
    Hitlag frozen{};
    frozen[i]=true;
    const double lag=i?16.:14., other=i?14.:16.;
    History h;
    h.modes=Modes{true,true};
    // Both press together. Only one freezes, then releases during hitlag.
    for (int k=0;k<7;++k) h.push(owners,k<3?both:input(),frozen);
    const auto saved=h;
    auto replay=[&](bool last_frozen) {
      h=saved;
      h.push(owners,input(),last_frozen?frozen:Hitlag{});
      for (int k=0;k<6;++k) h.push(owners,input());
      // The last frozen tick determines whether contact is age 6 or 7.
      CHECK(land(h.seats[i],lag)==(last_frozen?lag/2:lag));
      CHECK(h.seats[i].timer.flash()==(last_frozen?hit:miss));
      CHECK(land(h.seats[1-i],other)==other);
      CHECK(h.seats[1-i].timer.flash()==miss);
      return h;
    };
    const auto predicted=replay(false);
    const auto corrected=replay(true);
    CHECK(predicted.seats[1-i]==corrected.seats[1-i]);
    CHECK(replay(false)==predicted && replay(true)==corrected);

    // A physical hold predating the freeze has no pressed bit left to
    // retain. The other seat can still land from its own new press.
    h={};
    h.modes=Modes{true,true};
    auto held=both;
    held.player[1-i].buttons=0;
    h.push(owners,held);
    h.push(owners,held);
    for (int k=0;k<8;++k) h.push(owners,held,frozen);
    h.push(owners,both);
    CHECK(land(h.seats[i],lag)==lag && h.seats[i].timer.flash()==miss);
    CHECK(land(h.seats[1-i],other)==other/2 && h.seats[1-i].timer.flash()==hit);

    // Losing the owner during the freeze must discard the retained edge.
    for (bool gap:{false,true}) {
      h=saved;
      auto next=owners;
      if (gap) h.push(std::nullopt,input(),frozen);
      else ++next[i].handle;
      h.push(next,input(),frozen);
      h.push(next,input());
      CHECK(land(h.seats[i],lag)==lag && h.seats[i].timer.flash()==miss);
    }
  }
}

void correction() {
  History h;
  h.push(owners,input(os::PAD_L,os::PAD_R));
  CHECK(h==History{});
  h.modes=Modes{true,true};
  h.push(owners,input(os::PAD_L));
  const auto saved=h;
  auto replay=[&](bool release) {
    for (int k=1;k<=7;++k)
      h.push(owners,input(k==1 && release?0u:unsigned(os::PAD_L),k==1?unsigned(os::PAD_R):0u));
    return std::array{land(h.seats[0],14),land(h.seats[1],16)};
  };
  CHECK(replay(false)==std::array{14.,8.});
  const auto held=h;
  h=saved;
  CHECK(replay(true)==std::array{7.,8.});
  CHECK(h.seats[1]==held.seats[1] && h.seats[0]!=held.seats[0]);
  h=saved;
  CHECK(replay(false)==std::array{14.,8.} && h==held);

  for (auto member:{&Binding::handle,&Binding::work,&Binding::motion,&Binding::status}) {
    h=held;
    auto changed=owners;
    ++(changed[0].*member);
    h.push(changed,input());
    CHECK(h.seats[0].timer.flash().amount==0 && h.seats[1].timer.flash().amount>0);
    CHECK(land(h.seats[0],14)==14);
  }
  h.push(std::nullopt,input());
  CHECK(h.modes==Modes{true,true} && h.seats==History{}.seats);
  h.push(owners,input());
  CHECK(land(h.seats[1],16)==16);
}

} // namespace

int main() {
  CHECK(parse("auto,auto")==Modes{false,false});
  CHECK(parse("auto,manual")==Modes{false,true});
  CHECK(parse("manual,auto")==Modes{true,false});
  CHECK(parse("manual,manual")==Modes{true,true});
  for (auto bad:{"","AUTO,auto","manual","auto, manual","manual,auto ","manual,manual,",",","0,10"})
    CHECK(!parse(bad));
  // A later action query must see the initial decision without
  // consuming another edge, even if the shoulder has since expired.
  {
    Seat s{};
    s.owner=owners[0];
    const double native=s.owner.kind==11 ? 14 : 16;
    CHECK(land(s,native)==native/2);
    const auto saved=s;
    Contact next;
    double lag=native;
    next.lag(s,24,109,lag);
    CHECK(lag==native/2 && saved==s);
    lag=native;
    next.lag(s,24,110,lag);
    CHECK(lag==native && saved==s);
    next.lag(s,0,109,lag);
    CHECK(lag==native && saved==s);
    s.duration=0;
    next.lag(s,24,109,lag);
    CHECK(lag==native);
  }
  ownership();
  order();
  timing();
  interrupted_ownership();
  hitlag_edges();
  correction();
  std::puts("PASS manual landing: owner links, 24 orders, 17 invalid contacts, 4 modes x 9 edge pairs, history replay");
}
