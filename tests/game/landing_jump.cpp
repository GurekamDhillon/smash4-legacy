// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic layout and button tests. No title or player needed.
#include "../../runtime/driver/landing_reader.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace driver;
using namespace driver::landing;
static_assert([] {
  using K = os::PadKind;
  constexpr K devices[]{K::None, K::GamePad, K::Pro, K::GameCube};
  constexpr bool permitted[4][4]{
      {false, false, false, false}, {false, false, true, false},
      {false, false, true, false}, {false, false, false, true}};
  for (unsigned a=0; a<4; ++a) for (unsigned b=0; b<4; ++b)
    if (supported_pair(devices[a],devices[b]) != permitted[a][b]) return false;
  return true;
}());
using Ram = std::map<uint32_t,uint32_t>;
constexpr uint32_t root=0x11000000, registry=0x12000000, pool=0x13000000;
static Ram world() {
  Ram m{{0x102f7024,root},{root+24,8},{0x1035184c,root+1000},
        {root+1000,registry},{registry,pool},{registry+8,2}};
  for(unsigned i=0;i<2;i++){
    const auto e=root+0x10000+i*0x10000, b=pool+(1-i)*0x76b0, a=b+560;
    const auto r=0x14000000+i*0x1000, q=r+0x400;
    m[root+36+i*4]=e;
    m[e+12]=m[e+0xdb4]=1; m[e+0xdc0]=b;
    m[b]=m[a]=i?0u:0x10017u; m[b+4]=i?23:11; m[b+8]=i; m[b+12]=a;
    m[b+28]=0x400; m[b+36]=0x10126c98;
    m[a+32]=m[a+29284]=r; m[r]=0x1012d42c; m[r+156]=a; m[r+160]=24u<<16;
    m[a+0x44]=m[a+0x727c]=q; m[q]=0x1012ccec; m[q+4]=a;
    m[q+0x38]=109; m[q+0x3c]=m[q+0x40]=m[q+0x44]=0;
    m[q+0x48]=i?0x3fcf684c:0x3fcb2cb3;
  }
  return m;
}
static auto resolve(const Ram& m, std::array<uint32_t,PLAYERS>* locations=nullptr) {
  return observe([&](uint32_t at)->std::optional<uint32_t>{
    assert(at>=0x10000000 && at<=0x1ffffffc && !(at&3));
    if(auto it=m.find(at);it!=m.end())return it->second;
    return {};
  },0x20000000,locations);
}
static void at(Actor& a, unsigned age) {
  float last=0,clock=0;
  for(unsigned tick=0;tick<age;++tick){last=clock;clock+=std::bit_cast<float>(a.rate);}
  a.clock=std::bit_cast<uint32_t>(clock);
  a.previous=std::bit_cast<uint32_t>(last);
}
static void directional(Actors actors) {
  // Invented rates. Back and up share a rate here to test motion identity.
  constexpr Timing rows[]={{11,110,0x3fa00000,18},{23,111,0x3f800000,8},
                           {23,112,0x3f800000,12},{11,113,0x40200000,9}};
  const auto sample=[&]{return std::optional{actors};};
  for(const auto& row:rows){
    unsigned i=row.kind==11?0:1;
    auto& a=actors[i];
    a.motion=row.motion;
    a.rate=row.rate;
    for(unsigned t=0;t<=row.ticks;++t){
      at(a,t);
      const auto lead=t+1>=row.ticks?0:row.ticks-t-1;
      assert(!early(a) && early(a,rows)==lead);
      for(unsigned w=0;w<=10;++w){
        History h{};
        Pads p{{{os::PadKind::GamePad,os::PAD_A},{os::PadKind::Pro,os::PAD_B}}};
        JumpButtons buttons{os::PAD_Y,os::PAD_X};
        p.player[i].buttons|=buttons[i];
        Windows windows{10,10};windows[i]=w;
        const auto expected=p.player[i].buttons & ~(w<10 && lead>w?buttons[i]:0u);
        const auto before=h;
        auto out=h.filter(p,windows,sample,buttons,rows);
        assert(out.player[i].buttons==expected && out.player[1-i].buttons==p.player[1-i].buttons);
        const auto snap=h;
        at(a,row.ticks);
        assert(h.filter(p,windows,sample,buttons,rows).player[i].buttons==expected);
        at(a,t);
        h=before;
        assert(h.filter(p,windows,sample,buttons,rows).player[i].buttons==expected && h==snap);
      }
    }
    at(a,2);
    const Timing duplicate[]={row,row};
    assert(!early(a,duplicate));
    for(auto field:{&Actor::status,&Actor::kind,&Actor::rate,&Actor::clock,&Actor::previous,&Actor::offset}){
      auto changed=a;
      changed.*field^=1;
      assert(!early(changed,rows));
    }
    a.motion=114;
    assert(!early(a,rows));
  }
}
int main(){
  for(auto bad:{"","1","0,","0,2,","0,00","-1,2","11,0","0,11","10,+0"," 1,2"})assert(!parse(bad));
  assert((parse("0,10")==Windows{0,10}) && (parse("10,0")==Windows{10,0}));
  const Ram ram=world();
  std::array<uint32_t,PLAYERS> clocks{};
  const auto observed=resolve(ram,&clocks);
  assert(clocks[0]==0x1400043c && clocks[1]==0x1400143c);
  Actor link{1,0,5,10,24,0,0,0,std::bit_cast<uint32_t>(7.f/6.f)};
  for (unsigned k=0;k<8;++k) {
    at(link,k);
    assert(short_of_takeoff(link)==(k==5));
  }
  at(link,5);
  const float delta=std::bit_cast<float>(link.rate);
  assert(std::bit_cast<float>(link.clock)+delta<7.f);
  assert(std::bit_cast<float>(link.clock+1)+delta==7.f);
  for(auto member:{&Actor::kind,&Actor::status,&Actor::motion,&Actor::clock,
                   &Actor::previous,&Actor::offset,&Actor::rate}) {
    Actor changed=link;
    changed.*member^=1;
    assert(!short_of_takeoff(changed));
  }
  assert(observed && observed->at(1).handle==0 && observed->at(0).handle==0x10017);
  directional(*observed);
  for(const auto& [address,value]:ram){
    auto changed=ram;
    changed.erase(address);
    clocks={};
    assert(!resolve(changed,&clocks) && !clocks[0] && !clocks[1]);
  }
  for(auto key:{root+36,root+40,registry,registry+8,pool+12,pool+560+32,pool+560+0x44,0x102f7024u}){
    auto changed=ram;
    changed[key]=0xffffffff;
    assert(!resolve(changed));
  }
  for(auto key:{pool+560, pool+8, pool+36, pool+28, pool+4}){
    auto changed=ram;
    changed[key]=(key==pool+28?0:key==pool+4?58:changed[key]+1);
    assert(!resolve(changed));
  }
  // Auto landing doubles neutral-air motion rates on both measured fighters.
  // A held edge remains suppressed across recovery. A fresh edge on the
  // actual recovery tick must still pass even when the window is zero.
  for (unsigned side=0; side<2; ++side) {
    auto fast=*observed;
    auto& a=fast[side];
    a.rate=side?0x404f684cu:0x404b2cb3u;
    const unsigned duration=side?8:7;
    for (unsigned age=0; age<=duration; ++age) {
      at(a,age);
      const unsigned distance=age+1>=duration?0:duration-age-1;
      assert(early(a)==distance);
      for(unsigned w=0;w<=10;++w){
        History h;
        Windows windows{10,10};
        windows[side]=w;
        Pads p{{{os::PadKind::GamePad,os::PAD_X},{os::PadKind::Pro,os::PAD_X}}};
        const auto sample_fast=[&]{return std::optional{fast};};
        auto filtered=h.filter(p,windows,sample_fast);
        assert(filtered.player[side].buttons==(distance>w?0u:unsigned(os::PAD_X)));
        assert(filtered.player[1-side].buttons==os::PAD_X);
        at(a,duration);
        assert(h.filter(p,windows,sample_fast).player[side].buttons==filtered.player[side].buttons);
        at(a,age);
      }
    }
    at(a,0);
    assert(early(a)==duration-1);
    a.rate^=1;
    assert(early(a)==0);
  }
  auto pair=*observed;
  auto sample=[&]{return std::optional{pair};};
  unsigned tested=0;
  for(unsigned i=0;i<2;i++){
    auto& a=pair[i];
    const unsigned recover=i?16:14;
    for(unsigned age=0;age<=recover;++age){
      at(a,age);
      auto lead=age+1>=recover ? 0 : recover-1-age;
      assert(early(a)==lead);
      for(unsigned w=0;w<=10;w++){
        Windows windows{10,10};windows[i]=w;
        History h;
        Pads p{{{os::PadKind::GamePad,os::PAD_A|os::PAD_X},{os::PadKind::Pro,os::PAD_X|os::PAD_B}}};
        p.player[i].left_x=-0.25f;
        auto before=h;
        auto out=h.filter(p,windows,sample);
        assert(bool(out.player[i].buttons&os::PAD_X)==(w==10||w>=lead));
        assert(out.player[i].left_x==-0.25f && (out.player[i].buttons & ~os::PAD_X)==(p.player[i].buttons & ~os::PAD_X));
        assert(out.player[1-i].buttons==p.player[1-i].buttons);
        auto snap=h;
        auto later=a;
        at(a,recover);
        assert(h.filter(p,windows,sample).player[i].buttons==out.player[i].buttons);
        auto released=p;
        released.player[i].buttons&=~os::PAD_X;
        h.filter(released,windows,sample);
        assert(h.filter(p,windows,sample).player[i].buttons==p.player[i].buttons);
        a=later;
        h=before;
        assert(h.filter(p,windows,sample).player[i].buttons==out.player[i].buttons && h==snap);
        auto unknown=[](){return std::optional<Actors>{};};
        h=before;
        assert(h.filter(p,windows,unknown).player[i].buttons==p.player[i].buttons);
        p.player[1].kind=os::PadKind::GameCube;
        assert(h.filter(p,windows,sample).player[i].buttons==p.player[i].buttons);
        ++tested;
      }
    }
    at(a,4);
    for(auto field:{&Actor::kind,&Actor::status,&Actor::motion,&Actor::clock,&Actor::previous,&Actor::rate,&Actor::offset}){
      auto wrong=a;
      wrong.*field^=1;
      assert(early(wrong)==0);
    }
  }
  for (auto device : {os::PadKind::Pro, os::PadKind::GameCube}) {
    History h;
    Pads p{{{device,os::PAD_X},{device,os::PAD_X}}};
    auto first=h.filter(p,Windows{0,10},sample);
    assert(first.player[0].buttons==0 && first.player[1].buttons==os::PAD_X);
    auto restored=h;
    pair[0].handle++;
    assert(h.filter(p,Windows{0,10},sample).player[0].buttons==0);
    pair[0].handle--;
    for(auto& seat:p.player)seat.kind=os::PadKind::None;
    restored.filter(p,Windows{0,10},sample);
    assert(restored==History{});
  }
  for(auto invalid:{"","x","x,y,y","x,a","y,1","x, y","x.y","y,X"})
    assert(!parse_buttons(invalid));
  for(auto mapping:{"x,x","x,y","y,x","y,y"}){
    auto buttons=parse_buttons(mapping);
    assert(buttons);
    for(unsigned i=0;i<2;++i){
      const auto key=mapping[2*i]=='x'?os::PAD_X:os::PAD_Y;
      assert((*buttons)[i]==key);
      Windows w{10,10}; w[i]=0;
      History h;
      Pads p{{{os::PadKind::GamePad,0},{os::PadKind::Pro,0}}};
      constexpr uint32_t all=os::PAD_A|os::PAD_X|os::PAD_Y;
      p.player[i].buttons=all & ~key;
      unsigned reads=0;
      auto poll=[&]{++reads;return sample();};
      assert(h.filter(p,w,poll,*buttons).player[i].buttons==(all & ~key) && !reads);
      for(auto& pad:p.player)pad.buttons=all;
      auto filtered=h.filter(p,w,poll,*buttons);
      assert(reads==1 && filtered.player[i].buttons==(all & ~key));
      assert(filtered.player[1-i].buttons==all && h.seats[i].held==key);
      const auto saved=h;
      auto missing=[](){return std::optional<Actors>{};};
      // If the first sample had no owner, the guest already saw the press.
      // Recovering ownership must not introduce a late release or new edge.
      History unknown;
      assert(unknown.filter(p,w,missing,*buttons).player[i].buttons==all);
      const auto gap=unknown;
      assert(unknown.filter(p,w,sample,*buttons).player[i].buttons==all);
      const auto recovered=unknown;
      unknown=gap;
      assert(unknown.filter(p,w,sample,*buttons).player[i].buttons==all && unknown==recovered);
      p.player[i].buttons&=~key;
      unknown.filter(p,w,sample,*buttons);
      p.player[i].buttons=all;
      assert(unknown.filter(p,w,sample,*buttons).player[i].buttons==(all & ~key));
      assert(h.filter(p,w,missing,*buttons).player[i].buttons==(all & ~key));
      auto replacement=pair;
      ++replacement[i].handle;
      auto next=[&]{return std::optional{replacement};};
      assert(h.filter(p,w,next,*buttons).player[i].buttons==(all & ~key));
      const auto changed=h;
      h=saved;
      assert(h.filter(p,w,next,*buttons).player[i].buttons==(all & ~key) && h==changed);
      p.player[i].buttons&=~key;
      h.filter(p,w,missing,*buttons);
      p.player[i].buttons=all;
      at(replacement[i],i?16:14);
      assert(h.filter(p,w,next,*buttons).player[i].buttons==all);
    }
  }
  for(unsigned i=0;i<2;i++){
    History h;
    Pads p{{{os::PadKind::GamePad,os::PAD_X},{os::PadKind::Pro,os::PAD_X}}};
    const auto absent=[](){return std::optional<Actors>{};};
    assert(h.filter(p,Windows{},sample).player[i].buttons==0);
    assert(h.filter(p,Windows{},absent).player[i].buttons==0);
    auto interrupted=p;
    interrupted.player[1-i]={};
    assert(h.filter(interrupted,Windows{},sample).player[i].buttons==0);
    assert(h.filter(p,Windows{},sample).player[i].buttons==0);
    interrupted.player[i].buttons=0;
    h.filter(interrupted,Windows{},absent);
    assert(h.filter(p,Windows{10,10},sample).player[i].buttons==os::PAD_X);
  }
  std::printf("PASS %u jump-window combinations and %zu absent reads\n",tested,ram.size());
}
