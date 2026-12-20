#pragma once
#include "drive_route.h"
#include "skateboard/core.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
namespace lookout {
// The drawing on a saved drive's TRACK page: the way driven, north up, as large as the page lets
// it be, with the start and the end, a mark for each thing on the alert list where it was loudest,
// and a scale. Marks that would cover each other are one, with how many it stands for.
//
// place() works out where everything goes, once; painting is then only drawing, since the display
// asks for a page strip by strip. North up and no map under it: the handheld has none.
class TrackPage final : public skateboard::Screen {
public:
    struct Group {int x,y;uint8_t first,count;bool alert;};    // `first` is its place among the marks given.
    static constexpr skateboard::Action MarkBase=700;           // And the first mark's place.
    // `marks` are places in route.marks, `alerts` whether each is an alert and not a warning.
    // The page is the size of the frame's content, whose top band the frame's header covers: the drawing is under it.
    static skateboard::Rect room(skateboard::Size s) {const int top=skateboard::chrome(s).header.h;return {0,top,s.width,s.height-top};}
    void place(skateboard::Size size,const skateboard::Theme& theme,const drives::Route* route,const uint8_t* marks,const bool* alerts,std::size_t count,const char* empty) {
        const auto r=room(size);empty_=empty;scale_=theme.textScale;pointCount_=0;groupCount_=0;bar_=0;barText_[0]=0;drawn_=false;
        if(!route || (!route->any && !count))return;
        double south=90,north=-90,west=180,east=-180;
        auto take=[&](int32_t n,int32_t e) {south=std::min(south,n*1e-6);north=std::max(north,n*1e-6);west=std::min(west,e*1e-6);east=std::max(east,e*1e-6);};
        for(std::size_t i=0;i<route->pointCount;++i)take(route->points[i].north,route->points[i].east);
        if(route->any)take(route->last.north,route->last.east);
        for(std::size_t i=0;i<count;++i)take(route->marks[marks[i]].north,route->marks[marks[i]].east);
        const double perNorth=111320,perEast=111320*std::cos((south+north)/2*3.14159265358979323846/180);
        const int edge=7*scale_,head=13*scale_+2,foot=14*scale_;   // Room for half a mark at each side, and for the end's flag above; the scale's line at the foot.
        const double wide=std::max(1,r.w-2*edge),high=std::max(1,r.h-head-edge-foot);
        // Never closer than 100 m across: a drive that stood still is a dot, not its receiver's wander.
        const double metres=std::max({100.0/std::min(wide,high),(east-west)*perEast/wide,(north-south)*perNorth/high});
        const double midNorth=(south+north)/2,midEast=(west+east)/2;
        auto x=[&](int32_t e) {return static_cast<int>(std::lround(r.x+r.w/2.0+(e*1e-6-midEast)*perEast/metres));};
        auto y=[&](int32_t n) {return static_cast<int>(std::lround(r.y+head+high/2.0-(n*1e-6-midNorth)*perNorth/metres));};
        auto add=[&](const drives::Route::Point& p) {
            const Dot d{static_cast<int16_t>(x(p.east)),static_cast<int16_t>(y(p.north)),p.gap};
            if(pointCount_ && !d.gap && dots_[pointCount_-1].x==d.x && dots_[pointCount_-1].y==d.y)return;
            if(pointCount_<dots_.size())dots_[pointCount_++]=d;
        };
        for(std::size_t i=0;i<route->pointCount;++i)add(route->points[i]);
        if(route->any){auto end=route->last;end.gap=route->gapWaiting;add(end);}
        for(std::size_t i=0;i<count;++i) {
            const auto& m=route->marks[marks[i]];const int mx=x(m.east),my=y(m.north);
            bool joined=false;
            for(std::size_t g=0;g<groupCount_ && !joined;++g)
                if(std::abs(groups_[g].x-mx)<box() && std::abs(groups_[g].y-my)<box()){++groups_[g].count;groups_[g].alert|=alerts[i];joined=true;}
            if(!joined && groupCount_<groups_.size())groups_[groupCount_++]={mx,my,static_cast<uint8_t>(i),1,alerts[i]};
        }
        // The longest round length that takes up to a third of the width.
        struct Length {double metres;const char* text;};
        static constexpr Length lengths[]={{15.24,"50 ft"},{30.48,"100 ft"},{60.96,"200 ft"},{152.4,"500 ft"},{304.8,"1000 ft"},{804.672,"0.5 mi"},{1609.344,"1 mi"},{3218.688,"2 mi"},
            {8046.72,"5 mi"},{16093.44,"10 mi"},{32186.88,"20 mi"},{80467.2,"50 mi"},{160934.4,"100 mi"}};
        for(const auto& l:lengths)if(l.metres/metres<=r.w/3.0){bar_=static_cast<int>(std::lround(l.metres/metres));std::snprintf(barText_,sizeof barText_,"%s",l.text);}
        drawn_=true;
    }
    bool drawn() const {return drawn_;}
    std::size_t groupCount() const {return groupCount_;}
    const Group& group(std::size_t i) const {return groups_[i];}
    std::size_t dotCount() const {return pointCount_;}
    skateboard::Rect groupRect(std::size_t i) const {const int b=box();return {groups_[i].x-b/2,groups_[i].y-b/2,b,b};}

    // The end's flag, pole and all. It flies to the right, or to the left where the page ends.
    skateboard::Rect flag(skateboard::Size s) const {
        if(!pointCount_)return {};
        const auto& b=dots_[pointCount_-1];const int wide=11*scale_,high=12*scale_;
        return {b.x+wide+2<=s.width?b.x:b.x+scale_-wide,b.y-high,wide,high+scale_};
    }

    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {
        p.fill({0,0,s.width,s.height},t.background);
        if(!drawn_){p.text(room(s),empty_,t.muted,t.textScale);return;}
        const skateboard::Rect strip=p.kept({0,0,s.width,s.height});
        for(std::size_t i=1;i<pointCount_;++i)way(p,strip,dots_[i-1],dots_[i],dots_[i].gap?t.muted:t.accent,dots_[i].gap);
        if(pointCount_) {                                      // The start is a ring, the end a checkered flag: red and yellow are the marks'.
            const auto& a=dots_[0];const auto& b=dots_[pointCount_-1];const int r=4*scale_;
            p.fill({a.x-r,a.y-r,2*r,2*r},t.success);p.fill({a.x-r/2,a.y-r/2,r,r},t.background);
            // The pole stands on the place itself, so the flag clears a start that is there too.
            const auto f=flag(s);const int c=2*scale_;
            p.fill({f.x-2,f.y-2,f.w+4,3*c+4},t.background);p.fill({b.x-2,f.y-2,scale_+4,f.h+4},t.background);
            p.fill({b.x,f.y,scale_,f.h},t.bright);
            for(int y=0;y<3;++y)for(int x=0;x<5;++x)if((x+y)%2==0)p.fill({f.x+(f.x==b.x?scale_:0)+x*c,f.y+y*c,c,c},t.bright);
        }
        for(std::size_t i=groupCount_;i-->0;) {                // The first is drawn last, on top.
            const auto& g=groups_[i];const auto r=groupRect(i);
            p.fill({r.x-1,r.y-1,r.w+2,r.h+2},t.background);p.fill(r,g.alert?t.danger:t.warning);
            char many[4];std::snprintf(many,sizeof many,"%u",unsigned(g.count));
            p.text(r,g.count>1?many:"!",t.background,scale_);
        }
        const int line=s.height-5*scale_,left=4*scale_;
        if(bar_) {
            p.fill({left,line,bar_,scale_},t.text);p.fill({left,line-2*scale_,scale_,3*scale_},t.text);p.fill({left+bar_-scale_,line-2*scale_,scale_,3*scale_},t.text);
            p.label({left+bar_+3*scale_,s.height-11*scale_,s.width/2,9*scale_},barText_,t.text,skateboard::Align::Left,scale_);
        }
        p.label({s.width-60*scale_,s.height-11*scale_,56*scale_,9*scale_},"NORTH UP",t.muted,skateboard::Align::Right,scale_);
    }
    skateboard::HitList hits(skateboard::Size s) const override {
        skateboard::HitList h;
        for(std::size_t i=groupCount_;i-->0;) {                // A finger's room around each; on top as it is drawn.
            const int b=std::max(box(),44);
            h.add(skateboard::intersect({groups_[i].x-b/2,groups_[i].y-b/2,b,b},room(s)),MarkBase+groups_[i].first,true,groups_[i].first+1u);
        }
        return h;
    }
private:
    struct Dot {int16_t x,y;bool gap;};
    int box() const {return 11*scale_;}
    void way(skateboard::Painter& p,skateboard::Rect strip,Dot a,Dot b,uint16_t color,bool dashed) const {
        const int thick=dashed?scale_:scale_+1,half=thick/2;
        if(std::max(a.y,b.y)+thick<strip.y || std::min(a.y,b.y)-thick>strip.y+strip.h || std::max(a.x,b.x)+thick<strip.x || std::min(a.x,b.x)-thick>strip.x+strip.w)return;
        const int dx=b.x-a.x,dy=b.y-a.y,steps=std::max({std::abs(dx),std::abs(dy),1});
        for(int i=0;i<=steps;++i) {
            if(dashed && i/(4*scale_)%2)continue;
            const int y=a.y+dy*i/steps-half;
            if(y+thick<=strip.y || y>=strip.y+strip.h)continue;
            p.fill({a.x+dx*i/steps-half,y,thick,thick},color);
        }
    }
    const char* empty_="";int scale_=1;bool drawn_=false;
    std::array<Dot,drives::Route::mostPoints+1> dots_{};std::size_t pointCount_=0;
    std::array<Group,drives::Route::mostMarks> groups_{};std::size_t groupCount_=0;
    int bar_=0;char barText_[12]{};
};
}
