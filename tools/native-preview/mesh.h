struct V { float x=0,y=0,z=0,u=0,v=0;bool good=false; };
struct Mat{float v[16];};
Vec transform(Vec a,const Mat& m){Vec q{};for(int j=0;j<4;j++)for(int k=0;k<4;k++)q[k]+=m.v[j*4+k]*a[j];return q;}
float halfval(unsigned b){auto e=(b>>10)&31;return (b&32768?-1.f:1.f)*ldexpf(float((b&1023)+(e?1024:0)),(e?int(e):1)-25);}
vector<float> zmem(width*height,1e10f);
struct Skin{DrawPacket::Buffer buf,palette; unsigned count;};
vector<Skin> skins;
int step=4;
// Why draws were left out of the requested frame. Counts only.
map<string,int> reasons;
bool skip(const char* why){++reasons[why?why:"no reason given"];return false;}
// The staged preview still uses the original base-level-only sampler.
template<class S>
bool mesh_sample(S& sampler,float u,float v,Vec& color){
 if constexpr(requires { sampler.sample(u,v,0.f,color); })return sampler.sample(u,v,0.f,color);
 else return sampler.sample(u,v,color);
}
// The last row of a camera matrix is its view direction, so its length is 1 whatever way the camera points.
// Asking for that row to be (0,0,-1) only accepts a camera that looks straight ahead: the pause camera does not.
bool perspective(const Mat& m){
 for(float f:m.v)if(!isfinite(f))return false;
 return fabs(sqrtf(m.v[3]*m.v[3]+m.v[7]*m.v[7]+m.v[11]*m.v[11])-1)<=.01f;
}
bool mesh(DrawPacket&p,int i){
 auto& b=p.bindings;auto& d=p.draw;
 if(d.shape==1&&d.inputs[0].bytes&&b.stream_out){
   skins.push_back({b.buffers[d.inputs[0].slot],b.stages[0].blocks[13],d.count});return true;
 }
 if(d.shape!=4||!d.indexed||d.count>200000||d.max_vertex>=100000)return false;
 auto &s=b.stages[0];auto matrix=[&](unsigned slot,Mat& m){
   if(s.blocks[slot].bytes<64)return false;auto a=ppc::span(s.blocks[slot].address,64,false);
   if(!a)return false;memcpy(m.v,a,64);return true;
 };
 Mat model,clip;
 if(!matrix(2,model)||!matrix(3,clip))return skip("mesh: no model or camera matrix");
 if(!perspective(clip))return skip("mesh: not a perspective camera");
 if(fabs(clip.v[15])<2)return skip("mesh: world origin next to the camera");
 if(d.inputs[0].location||d.inputs[0].bytes<12)return skip("mesh: first input is not a position");
 auto bf=b.buffers[d.inputs[0].slot];auto pal=s.blocks[13];
 const DrawPacket::Attribute* uv=nullptr;
 for(auto& a:d.inputs)if(a.location==2&&a.bytes>=4)uv=&a;
 if(!uv)return skip("mesh: no texture coordinates");
 if(bf.stride==64){
   bool ok=false;
   for(auto& sk:skins)if(sk.count==d.max_vertex+1){bf=sk.buf;pal=sk.palette;ok=true;break;}
   if(!ok)return skip("mesh: no streamed skin with this vertex count");
 }
 if(bf.stride<12||bf.stride>128)return skip("mesh: vertex stride");
 auto attr=b.buffers[uv->slot];
 auto &px=b.stages[1];
 Sampler sampler;
 bool textured=sampler.prepare(px,0,0,{});
 auto ptr=ppc::span(bf.address,(d.max_vertex+1)*bf.stride,false);
 if(!ptr||!attr.stride)return skip("mesh: vertices outside memory");
 vector<V> vv(d.max_vertex+1);
 for(unsigned j=0;j<vv.size();++j){
   const auto a=ptr+j*bf.stride;
   Vec v={0,0,0,1};for(int k=0;k<3;k++)v[k]=bit_cast<float>(guest(a+4*k));
   if(bf.stride==44 && pal.bytes>=128){
    Vec blended{};float sum=0;
    for(int k=0;k<4;k++){
     float f=a[40+k]/255.f;if(!f)continue;
     unsigned off=64+16*step*a[36+k];
     if(off+64>pal.bytes)continue;
     auto m=ppc::span(pal.address+off,64,false);if(!m)continue;
     Mat mt;memcpy(mt.v,m,64);
     auto w=transform(v,mt);for(int l=0;l<4;l++)blended[l]+=w[l]*f;
     sum+=f;
    }
    if(sum>.98f)v=blended;
   }
   v=transform(transform(v,model),clip);
   auto u=ppc::span(attr.address+j*attr.stride+uv->offset,4,false);
   if(!u||!(v[3]>.01f))continue;
   float x=(1+v[0]/v[3])*.5f*width,y=(1-v[1]/v[3])*.5f*height;
   float tu=halfval(u[0]*256+u[1]),tv=halfval(u[2]*256+u[3]);
   if(abs(x)<10000&&abs(y)<10000&&isfinite(tu)&&isfinite(tv))vv[j]={x,y,v[3],tu,tv,true};
 }
 int fragments=0;
 for(unsigned j=0;j+2<d.count;j+=3){
   unsigned ia=idx(p,j),ib=idx(p,j+1),ic=idx(p,j+2);
   if(max({ia,ib,ic})>=vv.size())continue;
   auto &a=vv[ia],&q=vv[ib],&c=vv[ic];if(!a.good||!q.good||!c.good)continue;
   float area=(q.x-a.x)*(c.y-a.y)-(c.x-a.x)*(q.y-a.y);if(abs(area)<.01f)continue;
   int x0=max(0,int(min({a.x,q.x,c.x}))),x1=min(width-1,int(max({a.x,q.x,c.x})));
   int y0=max(0,int(min({a.y,q.y,c.y}))),y1=min(height-1,int(max({a.y,q.y,c.y})));
   for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
    float u=((x+.5f-a.x)*(c.y-a.y)-(y+.5f-a.y)*(c.x-a.x))/area;
    float w=((q.x-a.x)*(y+.5f-a.y)-(q.y-a.y)*(x+.5f-a.x))/area;
    float t=1-u-w;if(t<0||u<0||w<0)continue;
    t/=a.z;u/=q.z;w/=c.z;float z=1/(t+u+w);auto at=y*width+x;
    if(z>zmem[at]+.0002f)continue;
    Vec col{.6,.6,.6,1};
    if(textured&&!mesh_sample(sampler,(t*a.u+u*q.u+w*c.u)*z,(t*a.v+u*q.v+w*c.v)*z,col))continue;
    if(col[3]<.35)continue;
    zmem[at]=z;unsigned value=0;
    for(int k=0;k<3;k++) value=value*256+unsigned(clamp(col[k],0.f,1.f)*255+.5f);
    canvas[at]=value*256+255;fragments++;
   }
 }
 printf("MESH %d tex%d n%u stride%u f%d\n",i,textured,d.count,bf.stride,fragments);
 return true;
}
