// A 32-bit BMP, top row first. Written by hand so it needs no Windows header.
void save_image(const char* name, const std::vector<unsigned>& px,int w,int h) {
 FILE* out=fopen(name,"wb"); if(!out) return;
 unsigned char head[54]={'B','M'};
 auto put=[&](int at,unsigned v,int bytes){for(int i=0;i<bytes;i++)head[at+i]=(unsigned char)(v>>(8*i));};
 put(2,54+w*h*4,4);put(10,54,4);put(14,40,4);put(18,w,4);put(22,unsigned(-h),4);put(26,1,2);put(28,32,2);
 fwrite(head,1,sizeof head,out);
 std::vector<unsigned> bgr(px);for(auto& c:bgr)c=(c>>8)|0xff000000;
 fwrite(bgr.data(),4,bgr.size(),out);fclose(out);
}
