#pragma once
// SPECTRUM's one page: the sweeps as a landscape with the newest in front (spectrum_terrain.h), the
// same sweeps laid flat under it, how busy the usual channels are, and one place read out. Drawn
// from a Sweep that keeps still while a frame is made; prepare() comes before each frame.
// spectrum_app.h makes it one of Lookout's pages.
#include "lookout_themes.h"
#include "spectrum_sweep.h"
#include "spectrum_terrain.h"
#include "skateboard/frame.h"
#include <cstdio>

namespace lookout {
class SpectrumPage final : public skateboard::Screen {
public:
    enum : skateboard::Action {Leave=1,Low,High,Hold,Forget,Plot};
    struct State {
        bool paused=false;
        int chosen=-1;                                  // The place tapped, or none: the page reads the loudest of late.
        const char* trouble=nullptr;                    // Said across the plots in place of a picture.
        const char* note="";                            // Said over the hills once there is a sweep.
        std::array<uint16_t,6> heat=heatChoices[0];     // The theme's set.
        bool lowOnly=false;                             // A radio with 2.4 GHz alone: the other band's button is shown and cannot be pressed.
    };
    SpectrumPage(const spectrum::Sweep& sweep,const State& state,SpectrumTerrain& terrain):sweep_(sweep),state_(state),terrain_(terrain) {}

    struct Layout {skateboard::Rect header,back,buttons,hills,axis,past,busy,reading;};
    // A page wider than a handheld's long side is laid out for a large board lying on its side (large()).
    static constexpr int handheldWide=480;
    static bool large(skateboard::Size size) {return size.width>handheldWide;}
    static Layout layout(skateboard::Size size) {
        Layout l;const int head=skateboard::chrome(size).header.h,tall=size.height>size.width,w=size.width;
        l.header={0,0,w,head};l.back={0,0,52,head};
        if(large(size)) {
            // The hills wide across the top and the flat sweeps under them, about seven parts to three; the reading and
            // the channels in one strip at the foot. Under the header a band is left for the words said over the
            // hills: a notice is laid there (the kit's bannerBounds), and then covers nothing of the plots.
            const int top=head+head*2/3;
            l.back={0,0,70,head};l.buttons={w-476,4,470,head-9};
            l.reading={8,size.height-58,w*56/100-12,54};
            l.busy={w*56/100+4,size.height-56,w*44/100-12,50};
            const int bottom=l.reading.y-4,pastH=std::clamp((bottom-top-28)*3/10,1,static_cast<int>(spectrum::Sweep::rows));
            l.past={0,bottom-pastH,w,pastH};
            l.axis={0,l.past.y-28,w,28};
            l.hills={0,top,w,std::min(l.axis.y-top,SpectrumTerrain::mostHigh)};
            return l;
        }
        l.buttons=tall?skateboard::Rect{8,head+7,w-16,skateboard::buttonHeight}:skateboard::Rect{170,4,w-176,head-9};
        const int top=tall?head+48:head+2;
        l.reading=tall?skateboard::Rect{8,size.height-56,w-16,52}:skateboard::Rect{8,size.height-44,w*56/100-12,42};
        l.busy=tall?skateboard::Rect{8,l.reading.y-40,w-16,34}:skateboard::Rect{w*56/100+4,size.height-42,w*44/100-12,38};
        // A large board upright has room over: the hills as high as their picture goes, and the flat sweeps have the rest.
        const int bottom=(tall?l.busy.y:l.reading.y)-4,both=bottom-20-top;
        const int pastH=tall && skateboard::largePage(size)?both-std::min(both*62/100,SpectrumTerrain::highFor(w)):tall?62:34;
        l.past={0,bottom-pastH,w,pastH};
        l.axis={0,l.past.y-20,w,20};
        l.hills={0,top,w,std::min(l.axis.y-top,SpectrumTerrain::highFor(w))};
        return l;
    }
    // Before each frame, with the sweep as it now is.
    void prepare(skateboard::Size size,const skateboard::Theme& t) {
        const Layout l=layout(size);
        ramp_=skateboard::Ramp(t.background,state_.heat);
        terrain_.make(sweep_,l.hills.w,l.hills.h,t,ramp_);
        // The loudest of the last dozen sweeps together, so the reading does not jump about.
        const std::size_t rows=std::min<std::size_t>(12,sweep_.rowsFilled());int best=0;loudest_=-1;
        for(std::size_t c=0;c<sweep_.band().cells();++c) {
            int sum=0;for(std::size_t r=0;r<rows;++r){const uint8_t v=sweep_.past(r,c);if(v!=spectrum::Sweep::unheard)sum+=v;}
            if(rows && sum>best && sum>=static_cast<int>(6*rows)){best=sum;loudest_=static_cast<int>(c);}
        }
        for(int i=0;i<groups();++i)busy_[static_cast<std::size_t>(i)]=share(i);
    }
    int shownCell() const {return state_.chosen>=0?state_.chosen:loudest_;}
    // The Wi-Fi channel of the place the reading is on, or 0 where there is none.
    unsigned shownChannel() const {const int c=shownCell();return c<0?0:spectrum::channelAt(middleMHz(c));}
    unsigned middleMHz(int c) const {
        const auto& band=sweep_.band();const uint8_t top=sweep_.live(static_cast<std::size_t>(c));
        if(band.cellKHz>=5000 || top==spectrum::Sweep::unheard)return band.cellMHz(static_cast<std::size_t>(c));
        const int reach=static_cast<int>(22000/band.cellKHz),last=static_cast<int>(band.cells())-1;
        const auto with=[&](int cell){const uint8_t v=sweep_.live(static_cast<std::size_t>(cell));return v!=spectrum::Sweep::unheard && v+6>=top;};
        int low=c,high=c;
        while(low>0 && c-low<reach && with(low-1))--low;
        while(high<last && high-c<reach && with(high+1))++high;
        // Only what has the shape of a network: an end found on both sides, and 12 to 24 MHz between them.
        // A quiet place, or a narrow signal, is where it is.
        const bool ended=low>0 && high<last && c-low<reach && high-c<reach;
        const unsigned wide=static_cast<unsigned>(high-low+1)*band.cellKHz/1000;
        if(!ended || wide<12 || wide>24)return band.cellMHz(static_cast<std::size_t>(c));
        return (band.cellMHz(static_cast<std::size_t>(low))+band.cellMHz(static_cast<std::size_t>(high))+1)/2;
    }
    // The share of the sweeps kept, 0 to 100, in which something stood well over the quiet there.
    int busy(int group) const {return busy_[static_cast<std::size_t>(group)];}
    // The place under a finger, or -1 outside the plots.
    int placeAt(skateboard::Size size,skateboard::Point at) const {
        const Layout l=layout(size);
        if(at.x<0 || at.x>=size.width || at.y<l.hills.y || at.y>=l.past.y+l.past.h)return -1;
        return at.x*static_cast<int>(sweep_.band().cells())/size.width;
    }
    // What changes from sweep to sweep: not the header and buttons.
    static skateboard::Rect moving(skateboard::Size size) {
        const Layout l=layout(size);const int from=large(size)?l.header.h:l.hills.y;
        return {0,from,size.width,size.height-from};
    }

    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
        using namespace skateboard;
        const Layout l=layout(size);
        if(frame(p,l,size,t,state_,sweep_.bandIndex()))return;
        terrain_.paint(p,l.hills.x,l.hills.y);
        if(!sweep_.sweeps())p.text(l.hills,"LISTENING",t.muted,t.textScale+1);
        else if(state_.note[0])p.label(large(size)?Rect{10,l.header.h,size.width-20,l.hills.y-l.header.h}:Rect{10,l.hills.y,size.width-20,18},state_.note,t.muted,Align::Left,t.textScale);
        paintAxis(p,l,t);paintPast(p,l);paintMark(p,l,t);paintBusy(p,l,t);paintReading(p,l,t);
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        skateboard::HitList hits;const Layout l=layout(size);
        hits.add(l.back,Leave);
        for(int i=0;i<4;++i)button(l,i,state_,sweep_.bandIndex()).addHit(hits);
        return hits;
    }
    // The page with no sweeps to draw it from, for a board that has the page's room only while the page is open
    // (spectrum_app.h): the same header and buttons, and across the plots the trouble, or that it listens, as
    // the page says before its first sweep. Only the way back takes a press.
    static void paintBare(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t,const State& state,uint8_t band) {
        const Layout l=layout(size);
        if(!frame(p,l,size,t,state,band))p.text(l.hills,"LISTENING",t.muted,t.textScale+1);
    }
    static skateboard::HitList bareHits(skateboard::Size size) {
        skateboard::HitList hits;hits.add(layout(size).back,Leave);
        return hits;
    }
private:
    // The header, the buttons, and the trouble across the plots where there is one. True: that was the page.
    static bool frame(skateboard::Painter& p,const Layout& l,skateboard::Size size,const skateboard::Theme& t,const State& state,uint8_t band) {
        using namespace skateboard;
        p.fill({0,0,size.width,size.height},t.background);
        p.fill(l.header,t.panel);p.fill({0,l.header.h-1,size.width,1},t.border);
        paintBack(p,l.back,t);
        p.label({l.back.w+10,0,size.height>size.width || large(size)?150:106,l.header.h-1},"SPECTRUM",t.accentHigh,Align::Left,t.textScale);
        if(size.height>size.width || large(size)) {
            const uint16_t lamp=state.paused?t.warning:t.success;
            p.label({(large(size)?l.buttons.x:size.width)-84,0,74,l.header.h-1},state.paused?"HELD":"LIVE",lamp,Align::Right,t.textScale);
        }
        for(int i=0;i<4;++i)button(l,i,state,band).paint(p,t);
        if(!state.trouble)return false;
        const Rect box{8,l.hills.y+8,size.width-16,l.past.y+l.past.h-l.hills.y-8};
        p.panel(box,t);p.text({box.x+6,box.y,box.w-12,box.h},state.trouble,t.warning,t.textScale);
        return true;
    }
    struct Group {const char* label;uint16_t from,to;};
    const Group& group(int i) const {
        static constexpr Group low[]={{"1",2403,2421},{"6",2428,2446},{"11",2453,2471}};
        static constexpr Group high[]={{"36",5170,5250},{"52",5250,5330},{"100",5490,5730},{"149",5735,5895}};
        return sweep_.bandIndex()?high[i]:low[i];
    }
    int groups() const {return sweep_.bandIndex()?4:3;}
    int share(int i) const {
        const Group& g=group(i);const std::size_t cells=sweep_.band().cells(),rows=sweep_.rowsFilled();
        std::size_t hit=0;
        for(std::size_t r=0;r<rows;++r) {
            unsigned loud=0;                            // One narrow blip is not a busy channel.
            for(std::size_t c=0;c<cells;++c){const unsigned mhz=sweep_.band().cellMHz(c);if(mhz>=g.from && mhz<g.to){const uint8_t v=sweep_.past(r,c);loud+=v!=spectrum::Sweep::unheard && v>=12;}}
            hit+=loud>=(sweep_.bandIndex()?2u:8u);
        }
        return rows?static_cast<int>(hit*100/rows):0;
    }
    static skateboard::Control button(const Layout& l,int i,const State& state,uint8_t band) {
        static constexpr skateboard::Action does[]={Low,High,Hold,Forget};
        const char* says[]={spectrum::bands[0].label,spectrum::bands[1].label,state.paused?"GO":"HOLD","CLEAR"};
        // Widths by the length of the words, so that none is drawn smaller than the others.
        static constexpr int from[]={0,32,56,76,100};
        const int x=l.buttons.x+l.buttons.w*from[i]/100,to=l.buttons.x+l.buttons.w*from[i+1]/100-(i<3?4:0);
        const auto can=i==1 && state.lowOnly?skateboard::Availability::Unavailable:skateboard::Availability::Available;
        return {{x,l.buttons.y,to-x,l.buttons.h},says[i],does[i],can,(i<2 && band==i) || (i==2 && state.paused)};
    }
    static void paintBack(skateboard::Painter& p,skateboard::Rect r,const skateboard::Theme& t) {
        p.fill({r.x,r.y,r.w,r.h-1},t.background);p.fill({r.x+r.w-1,r.y,1,r.h},t.border);
        const int x=r.x+r.w/2-9,y=r.y+r.h/2;
        p.fill({x+2,y-1,17,3},t.bright);
        for(int i=0;i<7;++i)p.fill({x+i,y-i-1,3,1+2*(i?0:1)},t.bright),p.fill({x+i,y+i,3,1},t.bright);
    }
    int across(int mhz,int wide) const {return (mhz-sweep_.band().lowMHz)*wide/(sweep_.band().highMHz-sweep_.band().lowMHz);}
    void paintAxis(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        using namespace skateboard;
        static constexpr uint8_t low[]={1,6,11},high[]={36,64,100,132,165};
        const bool five=sweep_.bandIndex()==1;
        const uint8_t* at=five?high:low;const int count=five?5:3;
        p.fill({0,l.axis.y,l.axis.w,1},t.border);
        for(int i=0;i<count;++i) {
            const int x=across(five?5000+at[i]*5:2407+at[i]*5,l.axis.w);
            p.fill({x,l.axis.y,1,4},t.muted);
            char word[8];std::snprintf(word,sizeof word,"%u",unsigned(at[i]));
            const int w=44,box=std::clamp(x-w/2,0,l.axis.w-w);
            p.text({box,l.axis.y+4,w,l.axis.h-5},word,t.muted,t.textScale);
        }
    }
    // The same sweeps laid flat, newest on top: where exactly, and for how long.
    void paintPast(skateboard::Painter& p,const Layout& l) const {
        using namespace skateboard;
        const Rect show=p.kept(l.past);if(show.h<=0)return;
        const int cells=static_cast<int>(sweep_.band().cells()),wide=std::min(l.past.w,SpectrumTerrain::mostWide);std::array<uint16_t,SpectrumTerrain::mostWide> line;
        for(int y=show.y;y<show.y+show.h;++y) {
            const int rows=static_cast<int>(spectrum::Sweep::rows),down=y-l.past.y;const std::size_t row=static_cast<std::size_t>(l.past.h>rows?down*rows/l.past.h:down);
            if(row>=sweep_.rowsFilled())break;
            for(int x=0;x<wide;++x) {
                const int at=std::clamp(x*cells*16/l.past.w-8,0,(cells-1)*16),c=at/16,part=at&15;
                const int a=sweep_.past(row,static_cast<std::size_t>(c)),b=sweep_.past(row,static_cast<std::size_t>(std::min(c+1,cells-1)));
                const int db=((a==spectrum::Sweep::unheard?0:a)*(16-part)+(b==spectrum::Sweep::unheard?0:b)*part)/16;
                line[static_cast<std::size_t>(x)]=ramp_[(db-3)*64/46];
            }
            p.pixels(0,y,line.data(),wide);
        }
    }
    // A line up from the place read out, and a ring where the live sweep crosses it.
    void paintMark(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        const int c=shownCell();if(c<0)return;
        const int cells=static_cast<int>(sweep_.band().cells()),x=std::clamp((2*c+1)*l.hills.w/(2*cells),6,l.hills.w-7);
        const uint8_t now=sweep_.live(static_cast<std::size_t>(c));
        const int floor=l.hills.y+l.hills.h,y=floor-terrain_.rise(now==spectrum::Sweep::unheard?0:now);
        for(int at=l.hills.y+20;at<l.past.y+l.past.h;at+=5)if(at<y-7 || at>l.axis.y+l.axis.h)p.fill({x,at,1,2},t.text);
        p.fill({x-5,y-5,11,11},t.background);p.fill({x-4,y-4,9,9},t.bright);p.fill({x-2,y-2,5,5},t.background);
    }
    void paintBusy(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        using namespace skateboard;
        const int n=groups();
        for(int i=0;i<n;++i) {
            const Rect r=cell(l.busy,i,n,1,6);const int of=busy(i);
            char word[16];std::snprintf(word,sizeof word,n>3?"%s":"CH %s",group(i).label);
            const int bar=r.h>=44?12:7;                 // Taller where the page is large.
            p.label({r.x,r.y,r.w,r.h-bar-3},word,t.text,Align::Left,t.textScale);
            const int bars=r.w/6;
            for(int b=0;b<bars;++b)p.fill({r.x+b*6,r.y+r.h-bar-1,4,bar},b*100<of*bars?ramp_[18+b*40/bars]:blend(t.background,t.border,90));
        }
    }
    // A Wi-Fi network is 20 MHz of nearly one loudness, and its loudest place may be anywhere in that: a network
    // on channel 6 read "CH 5" when its loudest place lay low in it. So the channel is read
    // at the middle of what lies within 6 of the loudest about it, where that has a network's width. Where a place
    // across the page is as wide as a channel (5 GHz) there is nothing to find the middle of.
    void paintReading(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        using namespace skateboard;
        const Rect r=l.reading;const int c=shownCell();
        if(c<0){p.text(r,sweep_.sweeps()?"ALL QUIET":"",t.muted,t.textScale);return;}
        const unsigned mhz=sweep_.band().cellMHz(static_cast<std::size_t>(c)),channel=shownChannel();
        const uint8_t now=sweep_.live(static_cast<std::size_t>(c));
        char where[16],what[24],level[12];
        std::snprintf(where,sizeof where,"%u MHz",mhz);
        if(channel)std::snprintf(what,sizeof what,"%s CH %u",state_.chosen<0?"LOUDEST":"PICKED",channel);
        else std::snprintf(what,sizeof what,state_.chosen<0?"LOUDEST":"PICKED");
        if(now==spectrum::Sweep::unheard)std::snprintf(level,sizeof level,"--");else std::snprintf(level,sizeof level,"+%u",unsigned(now));
        const int left=r.w*60/100,unit=t.textScale>=3?40:26;   // Room for "dB" at the page's own size.
        p.label({r.x,r.y,left,r.h/2},where,t.bright,Align::Left,t.textScale);
        p.label({r.x,r.y+r.h/2,left,r.h/2},what,t.accentHigh,Align::Left,t.textScale);
        p.label({r.x+left,r.y,r.w-left-unit-2,r.h},level,t.bright,Align::Right,t.textScale+2);
        p.label({r.x+r.w-unit,r.y+r.h/2-2,unit,r.h/2},"dB",t.muted,Align::Right,t.textScale);
    }
    const spectrum::Sweep& sweep_;
    const State& state_;
    SpectrumTerrain& terrain_;
    skateboard::Ramp ramp_;int loudest_=-1;std::array<int,4> busy_{};
};
}
