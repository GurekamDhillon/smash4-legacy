void save_image(const char* name, const std::vector<unsigned>& px,int w,int h) {
 FILE* out=fopen(name,"wb"); if(!out) return;
 BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
 fh.bfType=0x4D42; fh.bfOffBits=sizeof(fh)+sizeof(ih); fh.bfSize=fh.bfOffBits+w*h*4;
 ih.biSize=sizeof(ih); ih.biWidth=w; ih.biHeight=-h; ih.biPlanes=1; ih.biBitCount=32;
 fwrite(&fh,sizeof(fh),1,out);fwrite(&ih,sizeof(ih),1,out);
 std::vector<unsigned> bgr(px);for(auto& c:bgr)c=(c>>8)|0xff000000;
 fwrite(bgr.data(),4,bgr.size(),out);fclose(out);
}
