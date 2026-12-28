#pragma once
// SPECTRUM on a board whose radio gives no sweep, only sixteen energy readings: 2405 to 2480 MHz in steps
// of 5, each about 2 MHz wide, in whole dBm (an ESP32-S31's 802.15.4 energy detect). Coarse across and quick in time:
// sixteen places read four times each took 48 ms, so each place is read several times a row, and many rows are kept.
//
// What is drawn is what was read. Each place is a step as wide as its place across the page, never a curve
// through its neighbours; the scale marks the 2 MHz of each place that the radio listened to; the header says
// SIXTEEN READINGS. The width of Wi-Fi channels 1, 6 and 11 is drawn as a scale, not as a reading. What the
// nodes counted on each Wi-Fi channel is frames and not energy, and has its own colour and name.
//
// The layout is the handheld's page with steps for hills. A first pass: the handheld's sweep is the bar, and
// this is not it. No radio in here: the firmware gives each turn's readings to EnergyApp, and when a turn is
// taken is manager_spectrum_turn.h; the desk test draws made-up ones.
#include "lookout_themes.h"
#include "spectrum_app.h"
#include "skateboard/frame.h"
#include "skateboard/heat.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

namespace lookout::manager {
namespace energy {
inline constexpr int places=16;
constexpr int placeMHz(int place) {return 2405+5*place;}
inline constexpr int span=60;                           // The scale: this many dB up from the quiet.
inline constexpr int8_t unheard=127;

// The readings, a row at a time. add() for each reading of a turn, then close(); row 0 is the newest.
class Sweep {
public:
    static constexpr std::size_t rows=192;
    Sweep() {clear();}
    void clear() {
        filled_=newest_=0;taken_=0;readings_=0;quiet_=-100;held_.fill(unheard);open();
        for(auto& row:peak_)row.fill(unheard);
        for(auto& row:mean_)row.fill(unheard);
    }
    // A reading in dBm. One outside what the radio can say is dropped.
    void add(int place,int dbm) {
        if(place<0 || place>=places || dbm>0 || dbm<-126)return;
        const auto i=static_cast<std::size_t>(place);
        most_[i]=static_cast<int16_t>(std::max<int>(most_[i],dbm));sum_[i]+=dbm;++count_[i];++readings_;
    }
    // The row is over. False, and nothing kept, when no place was read.
    bool close(uint32_t ms) {
        bool any=false;for(const uint16_t c:count_)any=any || c;
        if(!any)return false;
        newest_=filled_?(newest_+1)%rows:0;filled_=std::min(filled_+1,rows);at_[newest_]=ms;++taken_;
        for(std::size_t i=0;i<places;++i) {
            const bool read=count_[i]!=0;
            peak_[newest_][i]=read?static_cast<int8_t>(most_[i]):unheard;
            mean_[newest_][i]=read?static_cast<int8_t>((sum_[i]-count_[i]/2)/count_[i]):unheard;
            if(read && (held_[i]==unheard || most_[i]>held_[i]))held_[i]=static_cast<int8_t>(most_[i]);
        }
        open();settle();
        return true;
    }
    std::size_t rowsFilled() const {return filled_;}
    uint32_t rowsTaken() const {return taken_;}
    uint32_t readings() const {return readings_;}
    int8_t peak(std::size_t row,int place) const {return row<filled_?peak_[at(row)][static_cast<std::size_t>(place)]:unheard;}
    int8_t mean(std::size_t row,int place) const {return row<filled_?mean_[at(row)][static_cast<std::size_t>(place)]:unheard;}
    int8_t held(int place) const {return held_[static_cast<std::size_t>(place)];}
    void forgetHeld() {held_.fill(unheard);}
    // How long ago a row was taken, by the newest.
    uint32_t agoMs(std::size_t row) const {return row<filled_?at_[newest_]-at_[at(row)]:0;}
    // The quiet, in dBm: the level a quarter of the last rows' averages are at or under.
    int quiet() const {return quiet_;}
    // dB over the quiet, 0 to `span`; 0 for a place not read.
    int over(int8_t dbm) const {return dbm==unheard?0:std::clamp(dbm-quiet_,0,span);}
    // Of the rows kept, the share (0 to 100) in which a place stood well over the quiet.
    int busy(int place) const {
        std::size_t hit=0;
        for(std::size_t r=0;r<filled_;++r)hit+=over(peak(r,place))>=loud;
        return filled_?static_cast<int>(hit*100/filled_):0;
    }
    // The same for a stretch of the band: rows in which two places or more within it did. One is a narrow thing.
    int busyOver(int fromMHz,int toMHz) const {
        std::size_t hit=0;
        for(std::size_t r=0;r<filled_;++r) {
            int n=0;for(int i=0;i<places;++i)n+=placeMHz(i)>=fromMHz && placeMHz(i)<=toMHz && over(peak(r,i))>=loud;
            hit+=n>=2;
        }
        return filled_?static_cast<int>(hit*100/filled_):0;
    }
    // The loudest place of the last dozen rows together, or -1 where all is quiet.
    int loudest() const {
        int best=0,where=-1;
        for(int i=0;i<places;++i)if(const int now=late(i);now>best && now>=6){best=now;where=i;}
        return where;
    }
    // A place's level of late: its loudest of each of the last dozen rows, averaged, in dB over the quiet.
    int late(int place) const {
        const std::size_t last=std::min<std::size_t>(12,filled_);int sum=0;
        for(std::size_t r=0;r<last;++r)sum+=over(peak(r,place));
        return last?sum/static_cast<int>(last):0;
    }
    // A place's loudest of the last thirty-two rows, in dB over the quiet.
    int recent(int place) const {
        const std::size_t last=std::min<std::size_t>(32,filled_);int most=0;
        for(std::size_t r=0;r<last;++r)most=std::max(most,over(peak(r,place)));
        return most;
    }
    // The Wi-Fi channel a place most likely belongs to, or 0. Sixteen readings cannot tell a channel from its
    // neighbour by one place; they can by the width of what stands there. A network's places reach nearly one
    // loudness, each in its own moment, so: the places about it whose loudest of late is within 6 dB of its
    // own, where those are three or four (a network is four places at most) with an end on both sides, and the
    // channel at their middle. A narrow thing, a quiet place, or five places alike have no channel.
    unsigned channel(int place) const {
        const int top=recent(place);
        if(top<loud)return 0;
        int low=place,high=place;
        while(low>0 && place-low<4 && recent(low-1)+6>=top)--low;
        while(high<places-1 && high-place<4 && recent(high+1)+6>=top)++high;
        const bool ended=(low==0 || recent(low-1)+6<top) && (high==places-1 || recent(high+1)+6<top);
        const int wide=high-low+1;
        if(!ended || wide<3 || wide>4)return 0;
        return spectrum::channelAt(static_cast<unsigned>((placeMHz(low)+placeMHz(high)+1)/2));
    }
    static constexpr int loud=10;                       // dB over the quiet that counts as something there.
private:
    std::size_t at(std::size_t row) const {return (newest_+rows-row)%rows;}
    void open() {most_.fill(-128);sum_.fill(0);count_.fill(0);}
    void settle() {
        std::array<int8_t,16*places> all;std::size_t n=0;
        for(std::size_t r=0;r<std::min<std::size_t>(16,filled_);++r)for(int i=0;i<places;++i)if(const int8_t v=mean(r,i);v!=unheard)all[n++]=v;
        if(!n)return;
        std::nth_element(all.begin(),all.begin()+n/4,all.begin()+n);quiet_=all[n/4];
    }
    std::size_t filled_=0,newest_=0;uint32_t taken_=0,readings_=0;int quiet_=-100;
    std::array<int16_t,places> most_{};std::array<int32_t,places> sum_{};std::array<uint16_t,places> count_{};
    std::array<int8_t,places> held_{};std::array<uint32_t,rows> at_{};
    std::array<std::array<int8_t,places>,rows> peak_{},mean_{};
};
}

// The rows as country seen from its near edge, as the handheld's (spectrum_terrain.h), but in steps: each row
// sixteen blocks with a gap between, the newest in front. Worked out once a frame into a picture of its own.
class EnergyHills {
public:
    static constexpr int mostWide=800,mostHigh=200,ridges=56,tallPart=78;
    // `left` and `pitch`: where the front row's first place begins, and how wide a place is there.
    void make(const energy::Sweep& sweep,int wide,int high,int left,int pitch,const skateboard::Theme& t,const skateboard::Ramp& ramp) {
        using skateboard::blend;
        wide_=std::min(wide,mostWide);high_=std::min(high,mostHigh);
        const int lift=high_*46/100,tall=high_*tallPart/100,middle=left+pitch*energy::places/2;
        const uint16_t haze=blend(t.background,ramp[11],120);
        for(int y=0;y<high_;++y)std::fill_n(picture_.begin()+y*wide_,wide_,blend(t.background,haze,std::min(150,y*190/high_)));
        std::array<int16_t,mostWide> skyline;skyline.fill(static_cast<int16_t>(high_));
        std::array<uint16_t,65> ink{};
        const int there=std::min<int>(ridges,static_cast<int>(sweep.rowsFilled()));
        for(int k=0;k<there;++k) {
            const int size=256*256/(256+k*188/ridges),foot=high_-2-lift*(256-size)/(256-256*256/(256+188));
            const int fog=k*200/ridges;
            for(int i=0;i<=64;++i)ink[static_cast<std::size_t>(i)]=blend(ramp[i],haze,fog);
            const int step=pitch*size,gap=std::max(256,step/14);                    // In 256ths of a pixel.
            const int from=middle-step*energy::places/512;
            for(int place=0;place<energy::places;++place) {
                const int x0=std::max(0,from+place*step/256),x1=std::min(wide_,from+((place+1)*step-gap)/256);
                const int db=sweep.over(sweep.peak(static_cast<std::size_t>(k),place)),usual=sweep.over(sweep.mean(static_cast<std::size_t>(k),place));
                const int h=std::max(1,db*tall/energy::span*size/256),top=std::max(0,foot-h),line=foot-usual*tall/energy::span*size/256;
                const int high=std::max(1,tall*size/256);
                for(int x=x0;x<x1;++x) {
                    int16_t& sky=skyline[static_cast<std::size_t>(x)];
                    if(top>=sky)continue;
                    const int side=x<x0+2?6:x>=x1-2?-8:0;               // Lit from the left.
                    for(int y=top;y<sky;++y) {
                        const int up=foot-y,at=std::clamp(up,0,high)*70/high;
                        int shade=y<top+2?at+18:(k?at*82/100+3:at+6)+side;
                        if(!k && db>usual+2 && y==line)shade+=14;       // In front: where its average stood under its loudest.
                        picture_[static_cast<std::size_t>(y*wide_+x)]=ink[static_cast<std::size_t>(std::clamp(shade,db<2?2:4,64))];
                    }
                    sky=static_cast<int16_t>(top);
                }
            }
        }
        // The loudest since CLEAR: a short bright line over each block in front.
        for(int place=0;place<energy::places;++place) {
            const int held=sweep.over(sweep.held(place));
            if(held<4)continue;
            const int y=std::max(0,high_-2-held*tall/energy::span),x0=left+place*pitch+4,x1=left+(place+1)*pitch-pitch/14-4;
            for(int x=std::max(0,x0);x<std::min(wide_,x1);++x)if((x-x0)%6<4)picture_[static_cast<std::size_t>(y*wide_+x)]=t.bright;
        }
    }
    int rise(int db) const {return std::clamp(db,0,energy::span)*(high_*tallPart/100)/energy::span+2;}
    void paint(skateboard::Painter& p,int x0,int y0) const {
        const skateboard::Rect show=p.kept({x0,y0,wide_,high_});
        for(int y=show.y;y<show.y+show.h;++y)p.pixels(show.x,y,&picture_[static_cast<std::size_t>((y-y0)*wide_+show.x-x0)],show.w);
    }
private:
    std::array<uint16_t,mostWide*mostHigh> picture_{};int wide_=0,high_=0;
};

// What the page is drawn from. Large: it lives in external memory.
struct EnergyRoom {energy::Sweep shown;EnergyHills land;};

class EnergyPage final : public skateboard::Screen {
public:
    enum : skateboard::Action {Leave=1,Hold,Forget};
    struct State {
        bool paused=false;
        int chosen=-1;                                  // The place tapped, or none: the page reads the loudest of late.
        const char* trouble=nullptr;                    // Said across the plots in place of a picture.
        std::array<uint16_t,6> heat=heatChoices[0];
    };
    EnergyPage(EnergyRoom& room,const State& state):room_(room),sweep_(room.shown),state_(state) {}

    struct Layout {skateboard::Rect header,back,hold,clear,plot,axis,past,low;int left=0,pitch=0;};
    static Layout layout(skateboard::Size size) {
        Layout l;const int head=skateboard::chrome(size).header.h,w=size.width,h=size.height;
        l.header={0,0,w,head};l.back={0,0,70,head};
        l.clear={w-122,7,116,head-15};l.hold={l.clear.x-104,7,98,head-15};
        l.pitch=std::max(1,(std::min(w,EnergyHills::mostWide)-80)/energy::places);l.left=(w-l.pitch*energy::places)/2;
        l.low={8,h-66,w-16,62};
        l.past={l.left,l.low.y-66,l.pitch*energy::places,60};
        l.axis={0,l.past.y-32,w,30};
        l.plot={0,head+2,std::min(w,EnergyHills::mostWide),std::clamp(l.axis.y-head-2,1,EnergyHills::mostHigh)};
        return l;
    }
    // Before each frame, with the sweep as it now is.
    void prepare(skateboard::Size size,const skateboard::Theme& t) {
        const Layout l=layout(size);
        ramp_=skateboard::Ramp(t.background,state_.heat);
        room_.land.make(sweep_,l.plot.w,l.plot.h,l.left,l.pitch,t,ramp_);
        loudest_=sweep_.loudest();
    }
    int shownPlace() const {return state_.chosen>=0?state_.chosen:loudest_;}
    // The place under a finger, or -1 outside the plots.
    static int placeAt(skateboard::Size size,skateboard::Point at) {
        const Layout l=layout(size);
        if(at.y<l.plot.y || at.y>=l.past.y+l.past.h || at.x<l.left || at.x>=l.left+l.pitch*energy::places)return -1;
        return (at.x-l.left)/l.pitch;
    }
    // What changes from row to row: not the header and its buttons.
    static skateboard::Rect moving(skateboard::Size size) {
        const int head=skateboard::chrome(size).header.h;return {0,head,size.width,size.height-head};
    }

    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
        using namespace skateboard;
        const Layout l=layout(size);
        p.fill({0,0,size.width,size.height},t.background);
        p.fill(l.header,t.panel);p.fill({0,l.header.h-1,size.width,1},t.border);
        paintBack(p,l.back,t);
        p.label({l.back.w+12,0,150,l.header.h-1},"SPECTRUM",t.accentHigh,Align::Left,t.textScale);
        p.label({l.back.w+176,0,l.hold.x-l.back.w-184,l.header.h-1},"2.4 GHz  SIXTEEN READINGS",t.muted,Align::Left,std::max(1,t.textScale-1));
        Control{l.hold,state_.paused?"GO":"HOLD",Hold,Availability::Available,state_.paused}.paint(p,t);
        Control{l.clear,"CLEAR",Forget}.paint(p,t);
        if(state_.trouble) {
            const Rect box{8,l.header.h+8,size.width-16,size.height-l.header.h-16};
            p.panel(box,t);p.text({box.x+6,box.y,box.w-12,box.h},state_.trouble,t.warning,t.textScale);
            return;
        }
        if(!sweep_.rowsFilled()){p.text({0,l.header.h,size.width,size.height-l.header.h},"LISTENING",t.muted,t.textScale+1);return;}
        room_.land.paint(p,l.plot.x,l.plot.y);
        paintAxis(p,l,t);paintPast(p,l);paintMark(p,l,t);paintLow(p,l,t);
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        skateboard::HitList hits;const Layout l=layout(size);
        hits.add(l.back,Leave);hits.add(l.hold,Hold);hits.add(l.clear,Forget);
        return hits;
    }
private:
    static void paintBack(skateboard::Painter& p,skateboard::Rect r,const skateboard::Theme& t) {
        p.fill({r.x,r.y,r.w,r.h-1},t.background);p.fill({r.x+r.w-1,r.y,1,r.h},t.border);
        const int x=r.x+r.w/2-13,y=r.y+r.h/2;
        p.fill({x+3,y-2,24,4},t.bright);
        for(int i=0;i<10;++i)p.fill({x+i,y-i-1,4,2},t.bright),p.fill({x+i,y+i-1,4,2},t.bright);
    }
    int edge(const Layout& l,int place) const {return l.left+place*l.pitch;}
    // Where a frequency is across the page: place 0's middle is 2405 MHz.
    int across(const Layout& l,int mhz) const {return l.left+((mhz-2405)*2+5)*l.pitch/10;}
    uint16_t heat(int db) const {return ramp_[std::max(0,db-2)*64/50];}
    // The megahertz each place listened to, as a mark 2 MHz wide; and Wi-Fi channels 1, 6 and 11, each a number
    // and its 20 MHz from end to end: a scale, not a reading.
    void paintAxis(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        using namespace skateboard;
        const int y=l.axis.y;
        p.fill({l.left-8,y,l.pitch*energy::places+16,1},t.border);
        for(int i=0;i<energy::places;++i) {
            const int wide=l.pitch*2/5,x=edge(l,i)+(l.pitch-wide)/2;
            p.fill({x,y+1,wide,3},i==shownPlace()?t.bright:t.muted);
        }
        for(const int channel:{1,6,11}) {
            const int x=across(l,2407+channel*5),half=l.pitch*2,rail=y+l.axis.h/2+2;
            const uint16_t ink=blend(t.background,t.accent,150);
            p.fill({x-half,rail,half-22,1},ink);p.fill({x+22,rail,half-22,1},ink);
            p.fill({x-half,rail-5,1,11},ink);p.fill({x+half-1,rail-5,1,11},ink);
            char word[4];std::snprintf(word,sizeof word,"%d",channel);
            p.text({x-22,y+6,44,l.axis.h-7},word,t.text,t.textScale);
        }
    }
    // The rows laid flat, newest on top, a line a row: when, and for how long.
    void paintPast(skateboard::Painter& p,const Layout& l) const {
        using namespace skateboard;
        const Rect show=p.kept(l.past);if(show.h<=0)return;
        const int gap=std::max(2,l.pitch/14);std::array<uint16_t,EnergyHills::mostWide> line;
        for(int y=show.y;y<show.y+show.h;++y) {
            const std::size_t row=static_cast<std::size_t>(y-l.past.y);
            if(row>=sweep_.rowsFilled())break;
            for(int i=0;i<energy::places;++i) {
                const uint16_t ink=heat(sweep_.over(sweep_.peak(row,i)));
                for(int x=0;x<l.pitch;++x)line[static_cast<std::size_t>(i*l.pitch+x)]=x<l.pitch-gap?ink:ramp_[0];
            }
            p.pixels(l.past.x,y,line.data(),l.past.w);
        }
    }
    // A line up from the place read out, and a ring where the front row stands there.
    void paintMark(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        const int c=shownPlace();if(c<0)return;
        const int x=edge(l,c)+(l.pitch-l.pitch/14)/2,floor=l.plot.y+l.plot.h;
        const int y=floor-room_.land.rise(sweep_.over(sweep_.peak(0,c)));
        for(int at=l.plot.y+8;at<y-10;at+=5)p.fill({x,at,1,2},t.text);
        p.fill({x-6,y-6,13,13},t.background);p.fill({x-5,y-5,11,11},t.bright);p.fill({x-3,y-3,7,7},t.background);
    }
    struct Group {const char* label;int from,to;};
    static constexpr Group groups[3]={{"CH 1",2405,2420},{"CH 6",2430,2445},{"CH 11",2455,2470}};
    // Under the hills: the place read out, its level, and how busy the three usual channels are.
    void paintLow(skateboard::Painter& p,const Layout& l,const skateboard::Theme& t) const {
        using namespace skateboard;
        const Rect r=l.low;const int left=r.w*30/100,big=r.w*22/100,small=std::max(1,t.textScale-1);
        for(int i=0;i<3;++i) {
            const Rect b=cell({r.x+left+big+24,r.y+10,r.w-left-big-24,r.h-14},i,3,1,14);
            const int of=sweep_.busyOver(groups[i].from,groups[i].to),bars=b.w/7;
            p.label({b.x,b.y,b.w,b.h-12},groups[i].label,t.text,Align::Left,small);
            for(int at=0;at<bars;++at)p.fill({b.x+at*7,b.y+b.h-9,5,8},at*100<of*bars?ramp_[18+at*40/bars]:blend(t.background,t.border,90));
        }
        const int c=shownPlace();
        if(c<0){p.label({r.x,r.y,left+big,r.h},"ALL QUIET",t.muted,Align::Left,t.textScale);return;}
        char where[16],what[24],level[8];
        std::snprintf(where,sizeof where,"%d MHz",energy::placeMHz(c));
        if(const unsigned channel=sweep_.channel(c))std::snprintf(what,sizeof what,"%s CH %u",state_.chosen<0?"LOUDEST":"PICKED",channel);
        else std::snprintf(what,sizeof what,state_.chosen<0?"LOUDEST":"PICKED");
        if(const int8_t now=sweep_.peak(0,c);now==energy::unheard)std::snprintf(level,sizeof level,"--");else std::snprintf(level,sizeof level,"%d",int(now));
        p.label({r.x,r.y+2,left,r.h/2},where,t.bright,Align::Left,t.textScale);
        p.label({r.x,r.y+r.h/2,left,r.h/2},what,t.accentHigh,Align::Left,small);
        p.label({r.x+left,r.y,big-52,r.h},level,t.bright,Align::Right,t.textScale+2);
        p.label({r.x+left+big-48,r.y+r.h/2-4,48,r.h/2},"dBm",t.muted,Align::Left,small);
    }
    EnergyRoom& room_;const energy::Sweep& sweep_;const State& state_;
    skateboard::Ramp ramp_;int loudest_=-1;
};

// The page as one of Lookout's (LookoutApp::spectrumGuest). No radio in it: the firmware asks wanted(), gives
// each turn's readings to turn(), and reads forgets() to know that CLEAR was tapped.
class EnergyApp final : public SpectrumGuest {
public:
    enum : skateboard::Action {PlaceBase=0x100};        // And the place across the band: a finger on the plots.
    EnergyApp(skateboard::Input& input,skateboard::Size size,EnergyRoom& room):input_(input),size_(size),room_(room),page_(room,state_) {}

    void open(const skateboard::Theme& theme,const std::array<uint16_t,6>& heat) override {
        theme_=&theme;state_.heat=heat;state_.chosen=-1;state_.paused=false;
        room_.shown.clear();fresh_=false;
    }
    // Whether readings are wanted now. The firmware asks only while the page is the one showing.
    bool wanted() const {return !state_.paused && !state_.trouble;}
    uint32_t forgets() const {return forgets_;}
    // One reading of a place, in dBm; then rowOver() once the turn is done. Not while a frame is being drawn.
    void reading(int place,int dbm) {room_.shown.add(place,dbm);}
    void rowOver(uint32_t ms) {if(room_.shown.close(ms))fresh_=true;}
    // Said across the plots in place of them, or nullptr.
    void trouble(const char* words) {if(words!=state_.trouble){state_.trouble=words;fresh_=true;}}
    const EnergyPage::State& state() const {return state_;}
    const energy::Sweep& sweep() const {return room_.shown;}

    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {page_.paint(p,size,t);}
    skateboard::HitList hits(skateboard::Size size) const override {return page_.hits(size);}
    const skateboard::Theme& theme() const override {return *theme_;}
    uint32_t generation() const override {return input_.generation();}
    uint32_t route() const override {return 1;}
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(event.phase!=skateboard::PointerPhase::Cancel && !state_.trouble) {
            const int place=EnergyPage::placeAt(size_,event.point);
            if(place>=0)return place!=state_.chosen?PlaceBase+static_cast<skateboard::Action>(place):0;
        }
        const skateboard::Action action=input_.dispatch(event,page_.hits(size_),ready);
        return action==EnergyPage::Leave?skateboard::exitAction:action;
    }
    skateboard::Repaint perform(skateboard::Action action) override {
        if(action>=PlaceBase && action<PlaceBase+energy::places) {
            state_.chosen=static_cast<int>(action-PlaceBase);
            return {EnergyPage::moving(size_),true,false};
        }
        switch(action) {
        case EnergyPage::Hold: state_.paused=!state_.paused;break;
        case EnergyPage::Forget: room_.shown.forgetHeld();++forgets_;state_.chosen=-1;break;
        default: return {{},true,false};
        }
        input_.reset();
        return {};
    }
    // A new row is drawn only where the plots are: the header and its buttons stand.
    bool tick(uint32_t) override {const bool fresh=fresh_;fresh_=false;return fresh;}
    skateboard::Repaint refreshed() override {return {EnergyPage::moving(size_),true,false};}
    void resized(skateboard::Size size) override {size_=size;}
    void beginFrame() override {if(theme_)page_.prepare(size_,*theme_);}
private:
    skateboard::Input& input_;skateboard::Size size_;EnergyRoom& room_;
    const skateboard::Theme* theme_=nullptr;EnergyPage::State state_{};EnergyPage page_;
    uint32_t forgets_=0;bool fresh_=false;
};
}
