// SPECTRUM's page on a board wider than a handheld (src/spectrum_page.h, large()), built with the picture 800
// across (LOOKOUT_SPECTRUM_WIDE): where its parts lie, that a notice across the page's head covers none of the
// plots, and that a radio with 2.4 GHz alone cannot be asked for 5 GHz. Signals made here: the desk has no radio.
#include "spectrum_app.h"
#include "skateboard/instruments.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
using namespace lookout::spectrum;
using lookout::SpectrumPage;

namespace {
// A sweep's bursts with a network's worth of tones about `mhz`, taken by the plan the sweep has.
void swept(Sweep& w,Transform& t,double mhz,int sweeps) {
    unsigned seed=3;const auto dice=[&]{seed=seed*1103515245u+12345u;return int((seed>>16)%7)-3;};
    for(int s=0;s<sweeps;++s)for(bool end=false;!end;end=w.next()) {
        const double center=w.centerMHz();
        const bool clipped=t.run([&](std::size_t i,int& re,int& im) {
            double a=dice()+14,b=dice()-9;
            for(double f=mhz-8.1;f<mhz+8.2;f+=0.4)if(std::abs(f-center)<10){const double turn=2*3.14159265358979*(f-center)/sampleMHz*double(i)+f;a+=9*std::cos(turn);b+=9*std::sin(turn);}
            re=int(std::lround(a));im=int(std::lround(b));
        });
        w.add(t,clipped);
    }
}
struct Paper final:skateboard::Painter {
    std::vector<uint16_t> at;int w,h;Paper(skateboard::Size s):at(std::size_t(s.width*s.height)),w(s.width),h(s.height){}
    void fill(skateboard::Rect r,uint16_t c) override {r=skateboard::intersect(r,{0,0,w,h});for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)at[std::size_t(y*w+x)]=c;}
};
}

int main() {
    static_assert(lookout::SpectrumTerrain::mostWide==800,"built with -DLOOKOUT_SPECTRUM_WIDE=800");
    const skateboard::Size whole{800,480},size=skateboard::navBarContent(whole);       // The 4.3" board's page over its bar: 800 by 418.
    assert(size.width==800 && size.height==418 && SpectrumPage::large(size) && !SpectrumPage::large({480,320}) && !SpectrumPage::large({320,480}));
    const skateboard::Theme theme=skateboard::sized(*lookout::themeChoices[0].theme,whole);
    const auto l=SpectrumPage::layout(size);
    const auto in=[&](skateboard::Rect r){return r.x>=0 && r.y>=0 && r.w>0 && r.h>0 && r.x+r.w<=size.width && r.y+r.h<=size.height;};
    // Every part on the page, the plots the page's whole width, one under the other, the strip at the foot under them.
    for(const auto& r:{l.header,l.back,l.buttons,l.hills,l.axis,l.past,l.busy,l.reading})assert(in(r));
    assert(l.hills.w==800 && l.past.w==800 && l.hills.h<=lookout::SpectrumTerrain::mostHigh && l.past.h<=int(Sweep::rows));
    assert(l.hills.y+l.hills.h<=l.axis.y && l.axis.y+l.axis.h==l.past.y && l.past.y+l.past.h<=l.reading.y && l.past.y+l.past.h<=l.busy.y && l.reading.x+l.reading.w<=l.busy.x);
    // The hills have about three parts of five of what the two plots share.
    {const int share=l.hills.h*100/(l.hills.h+l.past.h);assert(share>=65 && share<=75);}
    // A notice across the page's head lies over the band left for it, and over nothing of the plots or the buttons.
    {const auto banner=skateboard::bannerBounds(size);
     assert(banner.y==l.header.h && banner.y+banner.h<=l.hills.y && l.buttons.y+l.buttons.h<=banner.y);
     assert(SpectrumPage::moving(size).y==l.header.h);}                              // What is said there changes with the plots.

    {   // The same board held upright: its parts one under another with no room left over, the picture higher in the same memory.
        const skateboard::Size tall=skateboard::navBarContent({480,800});const auto u=SpectrumPage::layout(tall);
        const skateboard::Rect all[]={u.header,u.buttons,u.hills,u.axis,u.past,u.busy,u.reading};
        for(const auto& r:all)assert(r.x>=0 && r.w>0 && r.h>0 && r.x+r.w<=tall.width && r.y>=0 && r.y+r.h<=tall.height);
        for(std::size_t i=1;i<std::size(all);++i)assert(all[i].y>=all[i-1].y+all[i-1].h && all[i].y-all[i-1].y-all[i-1].h<=12);
        using Land=lookout::SpectrumTerrain;
        assert(u.hills.h<=Land::highFor(480) && Land::highFor(480)*480<=Land::mostWide*Land::mostHigh && Land::highFor(800)==Land::mostHigh && u.hills.h>u.past.h);
    }
    auto room=std::make_unique<lookout::SpectrumRoom>();auto taking=std::make_unique<Sweep>(0);auto t=std::make_unique<Transform>();
    skateboard::Input input;lookout::SpectrumApp app(input,size);
    app.room(room.get());app.lowOnly(true);
    app.open(theme,lookout::heatChoices[0]);
    taking->plan({2412,10,7});
    for(int s=0;s<20;++s){swept(*taking,*t,2437,1);app.row(*taking);}
    assert(app.tick(0));
    app.beginFrame();
    assert(room->land.wide()==800 && room->land.high()==l.hills.h);
    Paper paper(size);app.paint(paper,size,theme);
    // The front ridge stands where the network is and not where nothing is; the flat sweeps the same.
    const auto px=[&](int x,int y){return paper.at[std::size_t(y*size.width+x)];};
    const int foot=l.hills.y+l.hills.h-6,on=(2437-2400)*size.width/84,off=(2416-2400)*size.width/84;
    assert(px(on,foot-12)!=px(off,foot-12) && px(on,l.past.y+3)!=px(off,l.past.y+3));
    // What is said over the hills is said in the band under the header, and the hills' own top is theirs.
    {Paper noted(size);app.note("PHONE LINK PAUSED");app.beginFrame();app.paint(noted,size,theme);
     bool band=false,plots=false;
     for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(noted.at[std::size_t(y*size.width+x)]!=px(x,y))(y>=l.header.h && y<l.hills.y?band:plots)=true;
     assert(band && !plots);}
    // Channel 6 is the busy one, and the reading is on it.
    assert(app.state().chosen<0);
    {SpectrumPage page(room->shown,app.state(),room->land);page.prepare(size,theme);
     assert(page.busy(1)==100 && page.busy(0)==0 && page.busy(2)==0 && page.shownChannel()==6);
     assert(page.placeAt(size,{on,foot})>=0 && page.placeAt(size,{on,l.reading.y+5})<0 && page.placeAt(size,{on,l.header.h+5})<0);}
    // 2.4 GHz alone: 5 GHz is drawn and takes no press; HOLD and CLEAR do.
    const auto hits=app.hits(size);
    const auto button=[&](int i){static constexpr int from[]={0,32,56,76,100};return skateboard::Point{l.buttons.x+l.buttons.w*(from[i]+from[i+1])/200,l.buttons.y+l.buttons.h/2};};
    assert(hits.at(button(0))==SpectrumPage::Low && hits.at(button(1))==0 && hits.at(button(2))==SpectrumPage::Hold && hits.at(button(3))==SpectrumPage::Forget);
    assert(hits.at({10,10})==SpectrumPage::Leave);
    app.perform(SpectrumPage::High);assert(app.band()==0);
    app.perform(SpectrumPage::Hold);assert(app.onHold());app.perform(SpectrumPage::Hold);assert(!app.onHold());
    const uint32_t before=app.forgets();app.perform(SpectrumPage::Forget);assert(app.forgets()==before+1);
    // Without the switch 5 GHz is as it was.
    app.lowOnly(false);assert(app.hits(size).at(button(1))==SpectrumPage::High);
    // A board that hands the room over only while the page is open (roomLater): on the menu with none, drawn
    // bare with none, left by the way back alone, and no pointer of a room kept once it is taken away.
    {skateboard::Input touch;lookout::SpectrumApp late(touch,size);
     assert(!late.there());late.roomLater(true);late.lowOnly(true);assert(late.there());
     late.open(theme,lookout::heatChoices[0]);late.beginFrame();
     Paper bare(size);late.paint(bare,size,theme);
     const auto same=[&](const Paper& a,const Paper& b,int from,int to){for(int y=from;y<to;++y)for(int x=0;x<size.width;++x)if(a.at[std::size_t(y*size.width+x)]!=b.at[std::size_t(y*size.width+x)])return false;return true;};
     assert(late.hits(size).at({10,10})==SpectrumPage::Leave && late.hits(size).at(button(2))==0);
     late.perform(SpectrumPage::Hold);assert(!late.onHold());       // Nothing to hold.
     // The room handed over: the page itself, its header as the bare one's, and a frame asked for.
     auto second=std::make_unique<lookout::SpectrumRoom>();
     late.tick(0);late.room(second.get());assert(late.tick(0));
     late.beginFrame();Paper with(size);late.paint(with,size,theme);
     assert(same(bare,with,0,l.header.h) && late.hits(size).at(button(2))==SpectrumPage::Hold);
     // What is said of trouble is said bare too, across the plots and not in the header.
     late.room(nullptr);assert(late.there() && late.tick(0));
     late.trouble("NO MEMORY");late.beginFrame();
     Paper said(size);late.paint(said,size,theme);
     assert(same(bare,said,0,l.header.h) && !same(bare,said,l.hills.y,l.past.y+l.past.h));
     second.reset();                                                               // Gone: nothing of it is read again.
     late.beginFrame();late.tick(0);Paper after(size);late.paint(after,size,theme);
     assert(same(said,after,0,size.height) && late.hits(size).at({10,10})==SpectrumPage::Leave);}
    std::puts("spectrum wide: the large page's parts, the notice's band, 2.4 GHz alone");
    return 0;
}
