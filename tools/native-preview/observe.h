// What the CPU preview draws from each observed packet. Apart from preview.cpp so a test can run it without the game.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "draw_bridge.h"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace preview {
using namespace std;
using namespace gfx;
using namespace gfx::latte;
int idx(const DrawPacket& p,int i){
 auto& d=p.draw;
 if(!d.indexed)return d.first+i;
 int stride=d.index_format&1?4:2;
 auto ptr=ppc::span(d.indices+i*stride,stride,false);
 if(!ptr)return -1;
 unsigned x=0;
 for(int j=0;j<stride;j++)x=x*256+ptr[d.index_format<2?stride-1-j:j];
 if(p.bindings.restart_set&&x==p.bindings.restart)return -1;
 return d.first+x;
}
#include "bmp.h"
int width=960,height=540;
vector<unsigned> canvas(width*height);
#include "mesh.h"

set<uint64_t> requested;
int draws=0,meshdraws=0,unsupported=0;
void begin(){
 draws=meshdraws=unsupported=0;
 skins.clear();
 reasons.clear();
 fill(canvas.begin(),canvas.end(),0);
 fill(zmem.begin(),zmem.end(),1e10f);
}
void collect_frame(const DrawPacket& packet,void*) {
 if(!requested.count(diagnostic_frame))return;
 DrawPacket p=packet;
 auto& d=p.draw; auto& b=p.bindings;
 ++draws;
 if(d.shape==1){mesh(p,draws);return;}
 if(d.shape==6&&d.count==3){skip("full-screen triangle");return;}
 auto vp=[&](int k){return bit_cast<float>(b.viewport[k]);};
 if(!isfinite(vp(0)) || vp(0)<800 || vp(0)>1000){skip("viewport is not the 1920 screen");return;}
 if(mesh(p,draws)){++meshdraws;return;}
 if(b.color_control & 16){skip("color control bit 16");return;}
 for(int k=0;k<4;k++)b.viewport[k]=bit_cast<uint32_t>(vp(k)*width/1920.0f);
 b.scissor={0x80000000u,(unsigned)((height<<16)|width)};
 Raster raster(p);
 if(!raster.submit(canvas,width,height,{})){++unsupported;skip((string("raster: ")+(raster.fault?raster.fault:"unknown")).c_str());}
}
void output(){
 auto covered=count_if(canvas.begin(),canvas.end(),[](uint32_t c){return (c>>8)!=0;});
 fprintf(stderr,"CPU frame %llu submitted %d meshes %d unsupported %d nonblack %zu\n",diagnostic_frame,draws,meshdraws,unsupported,size_t(covered));
 for(auto& [why,n]:reasons)fprintf(stderr,"CPU skip %llu %d %s\n",diagnostic_frame,n,why.c_str());
 if(!covered)return;
 auto file=string("screens/")+to_string(diagnostic_frame)+".bmp";
 save_image(file.c_str(),canvas,width,height);
}
}
