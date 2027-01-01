#pragma once
// The sweeps as country seen from its near edge: the newest in front at full size, the older ones
// behind it, narrower, higher up the picture and fading into the dark. Worked out once a frame into
// a picture of its own, nearest first, so what stands behind something costs nothing.
#include "spectrum_sweep.h"
#include "skateboard/heat.h"
#include <algorithm>
#include <array>
#include <cstdint>

// The picture's most across: a handheld's long side. A wider board's build says its own (LOOKOUT_SPECTRUM_WIDE).
#ifndef LOOKOUT_SPECTRUM_WIDE
#define LOOKOUT_SPECTRUM_WIDE 480
#endif
// And its most high, likewise: a build whose hills are never that tall may say less and keep the room.
#ifndef LOOKOUT_SPECTRUM_HIGH
#define LOOKOUT_SPECTRUM_HIGH 240
#endif

namespace lookout {
class SpectrumTerrain {
public:
    static constexpr int mostWide=LOOKOUT_SPECTRUM_WIDE,mostHigh=LOOKOUT_SPECTRUM_HIGH,ridges=44,topDb=60;
    // A wide board held upright: the same picture is narrower and so may be higher, in the same memory.
    static constexpr int narrow=480,highest=mostWide>narrow?mostWide*mostHigh/narrow:mostHigh;
    static constexpr int highFor(int wide) {return mostWide>narrow && wide>0?std::min(highest,mostWide*mostHigh/wide):mostHigh;}
    static constexpr int tallPart=80;                   // Of the picture, for a signal at the top of the scale in front.
    // `lift` is how far up the picture the last ridge's foot is.
    void make(const spectrum::Sweep& sweep,int wide,int high,const skateboard::Theme& t,const skateboard::Ramp& ramp) {
        wide_=std::min(wide,mostWide);high_=std::min(high,highFor(wide_));
        const int lift=high_*44/100,tall=high_*tallPart/100,cells=static_cast<int>(sweep.band().cells());
        // Distance fades into a haze of the ramp's own deep end, and the sky over it into the paper.
        const uint16_t haze=skateboard::blend(t.background,ramp[11],120);
        for(int y=0;y<high_;++y)std::fill_n(picture_.begin()+y*wide_,wide_,skateboard::blend(t.background,haze,std::min(150,y*190/high_)));
        std::array<int16_t,mostWide> skyline;skyline.fill(static_cast<int16_t>(high_));
        std::array<uint16_t,65> ink{};
        const int there=std::min<int>(ridges,static_cast<int>(sweep.rowsFilled()));
        for(int k=0;k<there;++k) {
            // Further is smaller: size 256 in front, 148 at the back.
            const int size=256*256/(256+k*188/ridges),foot=high_-2-lift*(256-size)/(256-256*256/(256+188));
            const int fog=k*205/ridges;
            for(int i=0;i<=64;++i)ink[static_cast<std::size_t>(i)]=skateboard::blend(ramp[i],haze,fog);
            const int half=wide_*size/512,from=std::max(0,wide_/2-half),to=std::min(wide_,wide_/2+half);
            // A height's colour, worked out once a ridge and not once a pixel.
            const int high=std::max(1,tall*size/256);
            std::array<uint8_t,highest+1> tint;
            for(int up=0;up<=high && up<=highest;++up)tint[static_cast<std::size_t>(up)]=static_cast<uint8_t>(up*74/high);
            // Heights first, then the light: it comes from the left, so a slope that faces it shines and the far
            // side of the same hill lies in shade.
            std::array<int16_t,mostWide> loud;
            for(int x=from;x<to;++x) {
                const int at=std::clamp((x-wide_/2+half)*cells*16/(2*half)-8,0,(cells-1)*16),c=at/16,part=at&15;
                const int a=level(sweep,k,c),b=level(sweep,k,std::min(c+1,cells-1));
                loud[static_cast<std::size_t>(x)]=static_cast<int16_t>(std::min(a*(16-part)+b*part,topDb*16));
            }
            for(int x=from;x<to;++x) {
                const int db16=loud[static_cast<std::size_t>(x)];
                const int lean=loud[static_cast<std::size_t>(std::min(to-1,x+3))]-loud[static_cast<std::size_t>(std::max(from,x-3))];
                const int light=std::clamp(lean/14,-9,9);
                const int h=db16*tall/(topDb*16)*size/256,top=std::max(0,foot-h);
                int16_t& sky=skyline[static_cast<std::size_t>(x)];
                if(top>=sky)continue;
                for(int y=top;y<sky;++y) {
                    const int up=foot-y;                // Over its own foot: below it is the ground in front.
                    const int at=up>=0 && up<=high?tint[static_cast<std::size_t>(up)]:up*74/high;   // Its colour is its height, the same on every hill.
                    const int shade=y<top+(k?1:2)?at+16+light/2:up<0?3:(k?at*80/100+4:at+8)+light*std::min(up,12)/12;
                    picture_[static_cast<std::size_t>(y*wide_+x)]=ink[static_cast<std::size_t>(std::clamp(shade,0,64))];
                }
                sky=static_cast<int16_t>(top);
            }
        }
        // The loudest so far, as beads over the front.
        for(int x=0;x<wide_;x+=4) {
            const int c=std::min(cells-1,x*cells/wide_),held=std::min<int>(sweep.held(static_cast<std::size_t>(c)),topDb);
            if(held<4)continue;
            const int y=std::max(0,high_-2-held*tall/topDb);
            for(int i=0;i<2;++i)picture_[static_cast<std::size_t>(y*wide_+std::min(wide_-1,x+i))]=t.bright;
        }
    }
    int wide() const {return wide_;}
    int high() const {return high_;}
    // How far over the foot of the picture the front ridge stands at `db`.
    int rise(int db) const {return std::clamp(db,0,topDb)*(high_*tallPart/100)/topDb+2;}
    void paint(skateboard::Painter& p,int x0,int y0) const {
        const skateboard::Rect show=p.kept({x0,y0,wide_,high_});
        for(int y=show.y;y<show.y+show.h;++y) {
            p.pixels(show.x,y,&picture_[static_cast<std::size_t>((y-y0)*wide_+show.x-x0)],show.w);
        }
    }
private:
    static int level(const spectrum::Sweep& s,int row,int cell) {
        const int db=s.past(static_cast<std::size_t>(row),static_cast<std::size_t>(cell));
        return db==spectrum::Sweep::unheard?0:std::max(0,db-2);      // The quiet's own rustle is not country.
    }
    std::array<uint16_t,mostWide*mostHigh> picture_{};int wide_=0,high_=0;
};
}
