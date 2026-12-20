#pragma once
// The bar under the header that says what was just found. The kit's own gives each side half the bar, so a
// name of thirteen letters (FLOCK BATTERY) was drawn at half size, too small to read. Here the name has all the room its right-hand word leaves.
#include "font5x7.h"
#include "skateboard/instruments.h"

namespace lookout {
class Banner final : public skateboard::Screen {
public:
    Banner(const skateboard::BannerModel& model,const skateboard::Screen& base):model_(model),base_(base) {}
    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
        using namespace skateboard;
        base_.paint(p,size,t);
        if(!model_.visible)return;
        const Rect r=bannerBounds(size);
        // The level's colour as the ground and the darkest tone for the words: what it is on the left, what
        // it means on the right.
        p.fill(r,color(t,model_.role));
        const int s=t.textScale,said=Font::width(model_.message,s)+2,room=r.w-12-said-(said>2?8:0);
        p.label({r.x+6,r.y,room,r.h},model_.title,t.background,Align::Left,s);
        p.label({r.x+r.w-6-said,r.y,said,r.h},model_.message,t.background,Align::Right,s);
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        skateboard::HitList hits=base_.hits(size);
        if(!model_.visible)return hits;
        const skateboard::Rect r=skateboard::bannerBounds(size);
        if(model_.action)hits.add(r,model_.action,true);
        else hits.add(r,0xFFFFFFFEu,false);                  // Blocks what is under it even with nothing to do.
        return hits;
    }
private:
    const skateboard::BannerModel& model_;
    const skateboard::Screen& base_;
};
} // namespace lookout
