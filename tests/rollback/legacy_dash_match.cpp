// SPDX-License-Identifier: GPL-3.0-or-later
// Offline test. Run legacy_dash_match IMAGE PADS GAME stock|auto in separate directories.
// Supply dash.txt from game/prepare.py in the auto directory. Keep the traces private.
// A v304 match already reached by the user's script. No guest hooks.
#include "motion_probe.h"
namespace {
constexpr U base=3253, lead=24, hold=8;
Script script;
struct Trial { int p1,p2; U prep; };
constexpr Trial trials[]{
    {0,0,0},{1,0,0},{-1,0,0},{0,-1,0},{0,1,0},
    {1,-1,0},{-1,1,0},{1,1,0},{-1,-1,0},
    {-1,0,lead},{0,1,lead},{-1,1,lead}
};
constexpr U ntrials=sizeof trials/sizeof trials[0];
Event tick(const Trial& t,U k,bool predict=false) {
    need(frame()==base+k,"step boundary");
    auto p=script.at(base+k);
    need(p.player[0].kind==os::PadKind::GamePad && p.player[1].kind==os::PadKind::Pro,"pad fixture");
    for (U s=0;s<2;++s) {
        auto& v=p.player[s];
        v=os::Pad{v.kind};
        const int sign=s?t.p2:t.p1;
        if (k<t.prep) v.left_x=k?0.f:sign*.55f;
        else if (!predict) v.left_x=float(sign);
    }
    need(step(p)==Step::Done && frame()==base+k+1,"step");
    auto event=sample();
    need(event.fighters[0].a.kind==11 && event.fighters[1].a.kind==23,"fixture fighters");
    return event;
}
} // namespace
int main(int argc,char** argv) {
    using namespace driver;
    if (argc!=5) return 2;
    const auto mode=std::string_view(argv[4]);
    if (mode!="stock" && mode!="auto") return 2;
    std::string why;
    need(script.read(argv[2],why) && script.id==0x38B97129C0872D9CULL,"pad script");
    os::Options opt{};
    opt.game=argv[3];
    if (mode=="auto") {
        opt.legacy_profile=true;
        opt.legacy_dash="dash.txt";
    }
    need(start(argv[1],opt),"boot");
    std::printf("dash212 %s 3253 38B97129C0872D9C\n",argv[4]);
    std::fflush(stdout);
    Event begin{};
    for (U i=0;i<3261;++i) {
        if (i==base) {
            capture_window_start();begin=sample();
            need(begin.fighters[0].a.kind==11 && begin.fighters[1].a.kind==23,"fixture fighters");
        }
        need(frame()==i && step(script.at(i))==Step::Done && frame()==i+1,"control");
        if (i>=3132) {std::printf("ref %u",i);emit(pictures(),hashes());std::puts("");}
    }
    std::fflush(stdout);
    static Event expected[ntrials][lead+hold];
    U recovered=0;
    for (U pass=0;pass<2;++pass) for (U n=0;n<ntrials;++n) {
        const U j=pass?ntrials-1-n:n;
        const auto& t=trials[j];
        need(restore(base) && frame()==base && sample()==begin,"start restore");
        report(pass,j,-1,begin);
        for (U k=0;k<t.prep+hold;++k) {
            if (pass && k && k==t.prep) capture();
            const auto e=tick(t,k);
            if (!pass) expected[j][k]=e;
            else need(expected[j][k]==e,"reverse-order repeat");
            report(pass,j,int(k),e);
        }
        if (pass) {
            const Event& before=t.prep?expected[j][t.prep-1]:begin;
            auto reset=[&]{
                need(restore(base+t.prep) && frame()==base+t.prep && sample()==before,"correction restore");
            };
            reset();
            bool distinct=false;
            for (U k=t.prep;k<t.prep+7;++k) {
                const auto e=tick(t,k,true);
                distinct|=!(e==expected[j][k]);
            }
            need(distinct==(j!=0),"prediction control");
            reset();
            for (U k=t.prep;k<t.prep+7;++k) {
                const auto e=tick(t,k);
                need(e==expected[j][k],"corrected replay");
                report(2,j,int(k),e);++recovered;
            }
        }
        std::fflush(stdout);
    }
    // These timings are properties of this recorded route, including the
    // initial facing directions and its short turn preparation.
    for (U j=0;j<ntrials;++j) for (U s=0;s<2;++s) {
        const auto& t=trials[j];
        const int sign=s?t.p2:t.p1;
        if (!sign) continue;
        const U onset=t.prep ? t.prep : U((s==0 && sign<0) || (s==1 && sign>0));
        const auto& prior=(onset?expected[j][onset-1]:begin).fighters[s];
        const auto& now=expected[j][onset].fighters[s];
        const auto& next=expected[j][onset+1].fighters[s];
        const float speed=s ? 1.75f : mode=="auto" ? 1.30f : 1.28f;
        need(now.a.status==3 && now.a.motion==17 && (now.mask & 4),"dash entry");
        need(now.slots[4]==std::bit_cast<U>(speed*sign),"initial velocity");
        need(prior.x==now.x && sign*(std::bit_cast<float>(next.x)-std::bit_cast<float>(now.x))>0,
             "displacement");
    }
    std::printf("done %u %u\n",ntrials,recovered);
}
