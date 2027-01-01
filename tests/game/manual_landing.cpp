// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -O2 -ffp-contract=off -I runtime/ppc tests/game/manual_landing.cpp -o manual_landing
// Synthetic module links, input edges and copied histories. No guest or renderer.
#include "../../runtime/driver/manual_landing.h"
#include "../../game/presentation/options.h"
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

auto resolve(const Ram& m,bool active=false) {
  auto read=[&](uint32_t addr)->std::optional<uint32_t>{
    CHECK(addr>=0x10000000 && addr<=limit-4 && !(addr&3));
    if (auto p=m.find(addr);p!=m.end()) return p->second;
    return {};
  };
  if (active) return driver::neutral::bind_active(read,limit);
  return driver::neutral::bind(read,limit);
}

void ownership() {
  const auto m=world();
  CHECK(resolve(m)==owners && resolve(m,true)==owners);
  for (const auto& entry:m) {
    auto bad=m;
    bad.erase(entry.first);
    CHECK(!resolve(bad) && !resolve(bad,true));
  }
  for (uint32_t k:{root+24,first+0x28,first+0x726c,owners[0].work,owners[0].work+0x1c}) {
    auto bad=m;
    bad[k]=0xffffffffu;
    CHECK(!resolve(bad) && !resolve(bad,true));
  }
  auto bad=m;
  bad[first+0x28]=bad[first+0x726c]=owners[1].work;
  CHECK(!resolve(bad) && !resolve(bad,true));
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

void independent_ownership() {
  for (unsigned lost=0;lost<2;++lost) {
    const unsigned kept=1-lost;
    const auto link=root+36+4*lost, other=root+36+4*kept;
    const auto memory=world();
    const auto entry=memory.at(link), object=memory.at(entry+0xdc0);
    auto vacancy=memory;
    vacancy[link]=0;
    const auto partial=resolve(vacancy,true);
    CHECK(!resolve(vacancy));
    // A missing manager entry is distinct from a failed read. The second
    // fighter has a legitimate zero handle and must still remain usable.
    CHECK(partial && (*partial)[lost]==Binding{} && (*partial)[kept]==owners[kept]);
    vacancy=memory;
    vacancy[entry+12]=vacancy[entry+0xdb4]=vacancy[entry+0xdc0]=0;
    CHECK(!resolve(vacancy) && resolve(vacancy,true)==partial);
    for (auto key:{entry+12,entry+0xdb4,entry+0xdc0}) {
      auto bad=vacancy;
      bad.erase(key);
      CHECK(!resolve(bad,true));
      bad[key]=memory.at(key); // partially cleared entry with stale fields
      CHECK(!resolve(bad,true));
      bad[key]=0xffffffffu;
      CHECK(!resolve(bad,true));
    }
    // An unreadable or ambiguous shared path fails for both seats.
    for (auto key:{root+24,registry,registry+8,other,owners[kept].work,
                   owners[kept].status+160,owners[kept].motion+0x48}) {
      auto bad=vacancy;
      bad.erase(key);
      CHECK(!resolve(bad,true));
    }
    vacancy[other]=0;
    CHECK(!resolve(vacancy,true));
    for (int alias=0;alias<6;++alias) {
      auto bad=memory;
      const auto peer=memory.at(memory.at(other)+0xdc0);
      if (alias==0) bad[link]=memory.at(other);
      if (alias==1) bad[entry+0xdc0]=peer;
      if (alias==2) bad[object]=bad[object+560]=memory.at(peer);
      if (alias==3) bad[object+560+32]=bad[object+560+29284]=owners[kept].status;
      if (alias==4) bad[object+560+0x44]=bad[object+560+0x727c]=owners[kept].motion;
      if (alias==5) bad[object+560+0x28]=bad[object+560+0x726c]=owners[kept].work;
      CHECK(!resolve(bad,true));
    }
    History h;
    h.modes=Modes{true,true};
    const double native=kept?16.:14., other_native=lost?16.:14.;
    auto both=input(os::PAD_R,os::PAD_L);
    h.push(owners,both);
    CHECK(land(h.seats[lost],other_native)==other_native/2);
    const auto saved=h;
    auto replay=[&](bool release) {
      h=saved;
      // The survivor's edge reaches age six on contact while the other
      // seat is empty. A corrected edge in the vacant seat cannot affect it.
      for (unsigned tick=1;tick<=6;++tick) {
        auto pads=both;
        pads.player[kept].buttons=0;
        if (release && tick==6) pads.player[lost].buttons=0;
        h.push(partial,pads);
        CHECK(h.seats[lost].owner==Binding{} && !h.seats[lost].duration &&
              h.seats[lost].timer.flash()==gameplay::LCancelFlash{});
      }
      CHECK(land(h.seats[kept],native)==native/2);
      h.push(owners,both);
      CHECK(land(h.seats[lost],other_native)==(release?other_native/2:other_native));
      return h;
    };
    const auto predicted=replay(false), corrected=replay(true);
    CHECK(predicted.seats[kept]==corrected.seats[kept] && predicted.seats[lost]!=corrected.seats[lost]);
    CHECK(replay(false)==predicted && replay(true)==corrected);

    // Another loss during recovery cannot restore the full lag or restart
    // the survivor's tint. A shared fault still drops the retained answer.
    for (int i=0;i<7;++i) h.push(partial,input());
    CHECK(h.seats[kept].timer.flash().amount==.85f*.5f);
    double lag=native;
    Contact{}.lag(h.seats[kept],24,109,lag);
    CHECK(lag==native/2);
    h.push(std::nullopt,input());
    CHECK(h.seats==History{}.seats);
  }
}

void mapped_edges() {
  // The settings belong to the current tag. Only the mapped sample may
  // reach the manual timer. A trigger mapped away from L/R loses travel.
  struct Tags final : presentation::OptionStore {
    std::string load(const std::string& name) override {
      if (name!="RIGHT" && name!="JUMP") return {};
      const auto controls=name=="RIGHT" ? "a 0\nb 1\nx 2\ny 3\nl 5\nr 0\n"
                                        : "a 5\nb 1\nx 2\ny 3\nl 2\nr 0\n";
      return std::string("s4-options-1\n")+controls+"zl 6\nzr 7\nmanual_landing 1\nbuffer 0\nrumble 1\n";
    }
    bool save(const std::string&,const std::string&) override { return false; }
  } tags;
  for (unsigned i=0;i<2;++i) {
    presentation::OptionsMenu menu;
    std::array<std::string,2> names{"JUMP","JUMP"};
    names[i]="RIGHT";
    CHECK(menu.open(tags,names));
    CHECK(menu.value(i,"l")==5 && menu.value(1-i,"l")==2);
    auto mapped=[&](float l,uint32_t buttons) {
      os::Pad raw{os::PadKind::GameCube,buttons};
      raw.left_trigger=l;
      raw.right_trigger=1.f;  // R maps to A on both ports.
      Pads pads{};
      for (int port=0;port<2;++port) pads.player[port]=menu.remap(port,raw);
      CHECK(pads.player[i].right_trigger==l && !pads.player[i].left_trigger);
      CHECK(!pads.player[1-i].right_trigger && !pads.player[1-i].left_trigger);
      return pads;
    };
    const auto lag=i?16.:14., other=i?14.:16.;
    auto mem=world();
    mem[root+36+4*(1-i)]=0;
    const auto partial=resolve(mem,true);
    CHECK(partial);
    History h;
    h.modes=Modes{true,true};
    h.push(owners,mapped(.30f,0));
    const auto saved=h;
    for (bool above:{false,true}) {
      h=saved;
      const auto raw=mapped(above?.31f:.30f,os::PAD_A);
      CHECK(raw.player[i].buttons==os::PAD_A && raw.player[1-i].buttons==os::PAD_R);
      // P2 or P1 can be absent at the instant its mapped digital edge
      // arrives. A continuous hold does not re-arm that seat on return.
      h.push(partial,raw);
      for (int k=1;k<7;++k) h.push(owners,raw);
      CHECK(land(h.seats[i],lag)==(above?lag/2:lag));
      CHECK(land(h.seats[1-i],other)==other);
      h.push(owners,mapped(.30f,0));
      h.push(owners,mapped(.31f,os::PAD_A));
      CHECK(land(h.seats[i],lag)==lag/2 && land(h.seats[1-i],other)==other/2);
    }
  }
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

void all_aerials() {
  constexpr unsigned native[2][5]={{14,22,16,12,20},{16,16,18,18,22}};
  for (unsigned i=0;i<2;++i) for (unsigned d=0;d<5;++d) {
    const auto motion=104+d, key=0x300001cu+d;
    const double lag=native[i][d];
    for (bool manual:{true,false}) for (unsigned age:{0u,6u,7u,8u}) {
      History h{};
      h.scope=Scope::AllAerials;
      h.modes=Modes{true,true};
      (*h.modes)[i]=manual;
      for (unsigned t=0;t<=age;t++) {
        auto p=input();
        if (!t || age==8) p.player[i].buttons=os::PAD_L;
        h.push(owners,p);
      }
      const auto saved=h;
      const double expected=(!manual || age<7)?lag/2:lag;
      auto apply=[&] {
        auto& seat=h.seats[i];
        Contact c;
        c.flag(true,52,motion,h.scope);
        c.committed(52,24,24,motion);
        c.attack(motion,24,motion);
        double value=lag;
        c.lag(seat,24,motion,value,key);
        CHECK(value==expected && seat.selector==key && seat.duration==expected);
        const auto color=seat.timer.flash();
        CHECK(manual ? color.amount==.85f && (age<7?color.g==1:color.r==1)
                     : color==gameplay::LCancelFlash{});
        CHECK(h.seats[1-i]==saved.seats[1-i]);
        for (unsigned t=0;t<7;++t) {
          h.push(owners,input());
          const auto prior=seat;
          for (unsigned j=0;j<5;++j) {
            // In particular, kind 23 has equal lag for N/F and B/U.
            double again=native[i][j];
            Contact{}.lag(seat,24,109+j,again,0x300001cu+j);
            CHECK(again==(d==j?expected:native[i][j]) && seat==prior);
            again=lag;
            Contact{}.lag(seat,24,109+j,again,key);
            CHECK(again==(d==j?expected:lag) && seat==prior);
          }
        }
      };
      apply();
      const auto done=h;
      h=saved;
      apply();
      CHECK(h==done);
      auto changed=owners;
      ++changed[i].handle;
      h.push(changed,input());
      CHECK(!h.seats[i].selector && !h.seats[i].duration);
      h=done;
      h.seats[i].clear_landing();
      CHECK(!h.seats[i].selector && !h.seats[i].duration);
      double later=lag;
      Contact{}.lag(h.seats[i],24,109+d,later,key);
      CHECK(later==lag);
    }
    for (unsigned fault=0;fault<14;++fault) {
      if (!d && fault==0) continue;
      Seat seat{};
      seat.owner=owners[i];
      if (fault==11) seat.owner.kind=54;
      if (fault==12) seat.owner.work=0;
      const auto original=seat;
      const auto other=104+(d+1)%5;
      Contact c;
      c.flag(fault!=1,52,fault==2?other:motion,fault==0?Scope::Neutral:Scope::AllAerials);
      c.committed(52,fault==3?22:24,24,fault==4?other:motion);
      c.attack(fault==5?other:motion,24,fault==6?other:motion);
      const auto selector=fault==7?0x300001cu+(d+1)%5:fault==8?0u:fault==9?0xffffffffu:key;
      double value=fault==10?lag+1:lag;
      const auto start=value;
      c.lag(seat,24,fault==13?other:motion,value,selector);
      CHECK(value==start && seat==original);
      c.lag(seat,24,motion,value,key);
      CHECK(value==start && seat==original);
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
  independent_ownership();
  mapped_edges();
  order();
  timing();
  all_aerials();
  interrupted_ownership();
  hitlag_edges();
  correction();
  std::puts("PASS manual landing: owner links, 24 orders, 17 invalid contacts, 4 modes x 9 edge pairs, history replay, 10 scoped aerials");
}
