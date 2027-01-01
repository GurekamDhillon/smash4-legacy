// SPDX-License-Identifier: GPL-3.0-or-later
// US v304 offline integration check. Keep the script, trace and all output private.
// Usage: landing_jump_match IMAGE SCRIPT TRACE GAME stock|P1,P2 [x,x|x,y|y,x|y,y]
// See docs/evidence/input-buffer.md for the control route and limitations.
#include "../../runtime/driver/script.h"
#include "../../runtime/driver/landing_reader.h"
#include "ppc.h"
#include <cstdio>
#include <cstdlib>
#include <string_view>
using namespace driver;
using namespace driver::landing;
constexpr unsigned base=3253, frames=88;
static void need(bool ok,const char* why) {
  if (!ok) {std::fprintf(stderr,"FAIL %llu %s\n",(unsigned long long)frame(),why);std::exit(3);}
}
static Actors actors() {
  auto s=observe([](uint32_t address)->std::optional<uint32_t>{
    const auto* b=ppc::span(address,4,false);
    if(!b)return {};
    return unsigned(b[0])<<24 | unsigned(b[1])<<16 | unsigned(b[2])<<8 | b[3];
  },ppc::RAM_SIZE);
  need(s && (*s)[0].kind==11 && (*s)[1].kind==23,"both owner paths");
  return *s;
}
struct Event {
  Hashes hash;
  uint32_t swaps;
  Actors pair;
  History filter;
  bool operator==(const Event&) const=default;
};
static Event sample(){return {hashes(),pictures(),actors(),history()};}
static Script script;
static JumpButtons jump=default_buttons;
static constexpr unsigned land[2]={52,35}, squat[2]={66,51},rise[2]={71,55};
// lead = -1 is no second press.
static Pads input(unsigned k,int lead,bool hold=false) {
  auto p=script.at(base+k);
  for(unsigned i=0;i<2;++i){
    auto& pad=p.player[i];pad=os::Pad{pad.kind};
    if (!k)pad.buttons=jump[i];
    if (k==(i?30:50))pad.buttons=os::PAD_A;
    if (lead>=0 && (k==squat[i]-lead || (hold && k>squat[i]-lead && k<squat[i]+1)))pad.buttons=jump[i];
  }
  return p;
}
static Event tick(unsigned k,int lead,bool hold=false) {
  need(frame()==base+k && step(input(k,lead,hold))==Step::Done,"step");
  return sample();
}
static void report(int lead,unsigned k,const Event& e){
  auto a=e.pair[0],b=e.pair[1];
  std::printf("tick %d %u %u %u %u %u %u %u %u %016llX %016llX %016llX %016llX\n",lead,k,
    a.status,a.motion,b.status,b.motion,e.filter.seats[0].held,e.filter.seats[1].held,e.swaps,
    (unsigned long long)e.hash.memory,(unsigned long long)e.hash.threads,
    (unsigned long long)e.hash.drawn,(unsigned long long)e.hash.heard);
}
int main(int argc,char** argv){
  if(argc!=6 && argc!=7)return 2;
  if(argc==7){
    const auto buttons=parse_buttons(argv[6]);
    if(!buttons)return 2;
    jump=*buttons;
  }
  const bool stock=std::string_view(argv[5])=="stock";
  const auto parsed=parse(argv[5]);
  if(!stock && !parsed)return 2;
  std::string why;
  need(script.read(argv[2],why) && script.id==0x38B97129C0872D9CULL,"script");
  const auto windows=parsed.value_or(Windows{10,10});
  os::Options config{};
  config.game=argv[4];
  config.legacy_profile=!stock;
  need(start(argv[1],config),"start");
  need(enable(windows,jump)==!stock && !enable(windows),"scope");
  std::FILE* trace=std::fopen(argv[3],"rb");need(trace,"reference");
  char line[600];
  for(int i=0;i<11;i++)need(std::fgets(line,sizeof line,trace),"header");
  std::printf("window %s\n",argv[5]);
  if(argc==7)std::printf("buttons %s\n",argv[6]);
  std::fflush(stdout);
  for(unsigned i=0;i<3261;++i){
    if(i==base)capture_window_start();
    need(step(script.at(i))==Step::Done && frame()==i+1,"warmup");
    if (i>=3132){
      unsigned at,p;unsigned long long a,b,c,d;
      need(std::fgets(line,sizeof line,trace)&&std::sscanf(line,"%u%u%llx%llx%llx%llx",&at,&p,&a,&b,&c,&d)==6,"read row");
      need(i==at && pictures()==p && hashes()==Hashes{a,b,c,d},"control changed");
    }
  }
  std::fclose(trace);std::puts("control 129");std::fflush(stdout);
  for(int lead=-1;lead<=11;lead++){
    need(restore(base),"base");
    std::array<Event,frames> expected;
    // Include one checkpoint while each requested jump is still held.
    for(unsigned k=0;k<frames;++k){
      if(lead>=0 && (k==squat[1]-lead || k==squat[0]-lead ||
          k==squat[1]-lead+1 || k==squat[0]-lead+1))capture();
      auto e=expected[k]=tick(k,lead);report(lead,k,e);
      for(unsigned s=0;s<2;++s){
        const auto& a=e.pair[s];
        if(k==land[s])need(a.motion==109 && a.status==24 && !a.clock,"landing");
        if(k==squat[s])need((a.status==10 && a.motion==24)==(lead>=0 && lead<=int(windows[s])),"squat");
        if(k==rise[s])need((a.status==11 && a.motion==26)==(lead>=0 && lead<=int(windows[s])),"hop");
      }
    }
    if(lead>=0)for(unsigned seat=0;seat<2;seat++){
      const unsigned press=squat[seat]-lead;
      need(restore(base+press+1) && sample()==expected[press],"held checkpoint");
      for(unsigned k=press+1;k<press+8;k++)need(tick(k,lead)==expected[k],"post-edge rewind");
      need(restore(base+press),"correction");
      for(unsigned k=press;k<press+7;k++)tick(k,-1);
      need(restore(base+press),"corrected restore");
      for(unsigned k=press;k<press+7;k++)need(tick(k,lead)==expected[k],"corrected input mismatch");
    }
    std::printf("checked %d\n",lead);std::fflush(stdout);
  }
  // Holding an out-of-window press must not manufacture another press when the window opens.
  for(int pass=0;pass<2;++pass){
    static std::array<Event,frames> held;
    need(restore(base),"held restore");
    for(unsigned k=0;k<frames;++k){
      auto e=tick(k,10,true);
      if(!pass){held[k]=e;report(12,k,e);}
      else need(held[k]==e,"held mismatch");
      for(unsigned s=0;s<2;++s)
        if(k==squat[s] && windows[s]<10)need(e.pair[s].status!=10,"held synthetic press");
    }
  }

  // Reuse the recorded contact state. Restore the old windows before
  // each new branch. Keep the other player's window zero throughout.
  if(!stock){
    unsigned cases=0,replayed=0;
    // The first 36 samples never differ between boundary tests. Preserve
    // that prefix and take the snapshot after the earlier landing.
    need(restore(base),"prefix restore");
    for(unsigned k=0;k<36;k++)tick(k,-1);
    capture();
    for(unsigned side=0;side<2;++side){
      for(unsigned w=0;w<=10;++w){
        for(unsigned lead: {0u,w,w+1}){
          need(restore(base+36) && configured()==windows,"restore original settings");
          need(!adjust(2,0)&&!adjust(1,11),"invalid setting");
          need(adjust(0,0)&&adjust(1,0)&&adjust(side,w),"set one window");
          Windows want{};want[side]=w;
          need(configured()==want,"independent windows");
          const auto pressed=squat[side]-lead;
          const auto start=pressed-1;
          std::array<Event,frames> trace{};
          for(unsigned k=36;k<frames;++k){
            if(k==start)capture();
            auto e=trace[k]=tick(k,int(lead));
            if(k==pressed)need(!adjust(side,0),"held input mutation");
            for(unsigned i=0;i<2;++i){
              bool accepts=lead<=want[i];
              if(k==squat[i])need((e.pair[i].status==10 && e.pair[i].motion==24)==accepts,"changed squat");
              if(k==rise[i])need((e.pair[i].status==11 && e.pair[i].motion==26)==accepts,"changed rise");
            }
          }
          need(adjust(side,(w+1)%11) && configured()!=want,"change future window");
          need(restore(base+start)&&configured()==want,"restore window");
          for(unsigned k=start;k<start+7;k++){
            const auto replay=tick(k,int(lead));
            if(argc==7){
              std::printf("reference %u %u ",side,w);
              report(int(lead),k,trace[k]);
              std::printf("restored %u %u ",side,w);
              report(int(lead),k,replay);
            }
            need(replay==trace[k],"rewind window");
            ++replayed;
          }
          ++cases;
          std::printf("boundary %u %u %u %u %u %u %u %u\n",side,w,lead,
                      trace[squat[0]].pair[0].status,trace[squat[1]].pair[1].status,
                      trace[rise[0]].pair[0].motion,trace[rise[1]].pair[1].motion,replayed);
        }
      }
    }
    need(cases==66 && replayed==462,"sweep count");
    std::puts("SWEEP 66 462");
  }
  std::puts("COMPLETE 129 controls, 13 tap branches, 24 corrections plus 24 held checkpoints, 2 hold passes");
}
