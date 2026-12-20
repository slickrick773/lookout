#pragma once
// Counts per channel as lit blocks: a front coloured by its height, a darker side, a bright top,
// and the scans before this one standing behind it in the haze. Seen from the front, a little
// from the left and from above. Each block asks the painter for its part, so a strip costs little.
#include "skateboard/heat.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace lookout {
struct Blocks {
    static constexpr int across=4,up=3;                 // One step back: right and up, in pixels.
    static constexpr int deep=2;                        // Steps a block itself goes back.
    const skateboard::Ramp& ramp;uint16_t haze;int tallest;      // Pixels for a full one.

    // The block whose front stands on the row `foot`, `back` steps behind the front rank of `ranks`.
    void paint(skateboard::Painter& p,int x,int foot,int wide,int high,int back=0,int ranks=1) const {
        x+=back*across;foot-=back*up;
        const int fog=back?70+back*120/std::max(1,ranks):0,right=deep*across,rise=deep*up;
        const skateboard::Rect show=p.kept({x,foot-high-rise,wide+right,high+rise});
        if(show.w<=0 || show.h<=0)return;
        const auto ink=[&](int i){return fog?skateboard::blend(ramp[i],haze,fog):ramp[i];};
        const int crest=shade(high);
        for(int y=show.y;y<show.y+show.h;++y) {
            const int h=foot-y;                         // 1 is the lowest row.
            if(h>high) {                                // The top, leaning back.
                const int lean=(h-high)*across/up;
                p.fill({x+lean,y,wide,1},ink(crest+(h==high+1?18:12)));
                // What is left of the side under it.
                side(p,x,y,wide,h,high,lean,right,ink);
                continue;
            }
            const int at=shade(h);
            p.fill({x,y,wide,1},ink(h==high?crest+20:at));
            if(h<high && wide>=8){p.fill({x,y,2,1},ink(at+9));p.fill({x+wide-2,y,2,1},ink(at-5));}
            side(p,x,y,wide,h,high,0,right,ink);
        }
    }
private:
    int shade(int h) const {return 8+h*48/std::max(1,tallest);}
    // The side's part of one row: it begins where the front ends and leans back with the top.
    template<class Ink> void side(skateboard::Painter& p,int x,int y,int wide,int h,int high,int lean,int right,Ink ink) const {
        const int reach=std::min(right,h*across/up);    // Near the ground it has not come out yet.
        if(reach>lean)p.fill({x+wide+lean,y,reach-lean,1},ink(std::max(3,shade(std::min(h,high))-14)));
    }
};
// The air behind: darker above, a little of the ramp's deep end near the ground.
inline void paintAir(skateboard::Painter& p,skateboard::Rect r,const skateboard::Theme& t,uint16_t haze) {
    const skateboard::Rect show=p.kept(r);
    for(int y=show.y;y<show.y+show.h;++y)p.fill({r.x,y,r.w,1},skateboard::blend(t.background,haze,std::min(150,(y-r.y)*190/std::max(1,r.h))));
}
}
