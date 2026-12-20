#pragma once
#include "skateboard/core.h"
#include <cstdio>
#include <vector>
class PpmDisplay final : public skateboard::Display {
public:
    explicit PpmDisplay(skateboard::Size s) : size(s), pixels(s.width*s.height) {}
    bool write(skateboard::Rect r,const uint16_t* data) override {
        for(int y=0;y<r.h;++y) for(int x=0;x<r.w;++x)
            pixels[(r.y+y)*size.width+r.x+x]=data[y*r.w+x];
        return true;
    }
    bool save(const char* path) const {
        std::FILE* f=std::fopen(path,"wb"); if(!f)return false;
        std::fprintf(f,"P6\n%d %d\n255\n",size.width,size.height);
        for(uint16_t p:pixels){
            const unsigned char rgb[] = {static_cast<unsigned char>(((p>>11)&31)*255/31),
                static_cast<unsigned char>(((p>>5)&63)*255/63),static_cast<unsigned char>((p&31)*255/31)};
            std::fwrite(rgb,1,3,f);
        }
        return std::fclose(f)==0;
    }
private:
    skateboard::Size size;
    std::vector<uint16_t> pixels;
};
