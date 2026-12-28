// SPECTRUM from sixteen energy readings (src/manager_spectrum.h), on the desk: the rows and what is kept of
// them, the quiet, how busy, which place is loudest and which Wi-Fi channel it is called, and the page as an
// application: HOLD, CLEAR, a finger on the plots, and a frame painted at the board's size and at a smaller
// one. And when the readings are taken (src/manager_spectrum_turn.h), against the board's real arbiter
// (src/own_radio.h), driven as the firmware's loop drives the two. Every reading is made up.
#include "manager_spectrum.h"
#include "manager_spectrum_turn.h"
#include "own_radio.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>
using namespace lookout::manager;
namespace {
// A row with every place at `quiet`, but for the places from `from` to `to`, at `loud`.
void row(energy::Sweep& s,uint32_t ms,int from=-1,int to=-1,int loud=-50,int quiet=-98) {
    for(int i=0;i<energy::places;++i)s.add(i,i>=from && i<=to?loud:quiet);
    assert(s.close(ms));
}
}
int main() {
    assert(energy::placeMHz(0)==2405 && energy::placeMHz(15)==2480);
    {   // A row: each place's loudest and its average, and the loudest since CLEAR.
        energy::Sweep s;
        assert(!s.close(0) && !s.rowsFilled());                 // Nothing read: no row.
        s.add(3,-60);s.add(3,-70);s.add(3,-80);s.add(4,-90);
        s.add(-1,-50);s.add(16,-50);s.add(3,1);s.add(3,-127);   // Not places, and not levels: dropped.
        assert(s.readings()==4 && s.close(100));
        assert(s.rowsFilled()==1 && s.peak(0,3)==-60 && s.mean(0,3)==-70 && s.peak(0,4)==-90);
        assert(s.peak(0,0)==energy::unheard && s.mean(0,0)==energy::unheard && s.over(energy::unheard)==0);
        assert(s.held(3)==-60 && s.held(0)==energy::unheard);
        s.add(3,-75);assert(s.close(225));
        assert(s.peak(0,3)==-75 && s.peak(1,3)==-60 && s.held(3)==-60 && s.agoMs(1)==125 && s.agoMs(0)==0);
        s.forgetHeld();assert(s.held(3)==energy::unheard);
        s.add(3,-71);assert(s.close(350) && s.held(3)==-71);
        assert(s.peak(5,3)==energy::unheard);                   // A row not there.
        s.clear();assert(!s.rowsFilled() && !s.readings() && s.held(3)==energy::unheard);
    }
    {   // No more rows are kept than there is room for, and the oldest goes first.
        energy::Sweep s;
        for(uint32_t r=0;r<energy::Sweep::rows+10;++r){s.add(0,-90+int(r%5));assert(s.close(r*10));}
        assert(s.rowsFilled()==energy::Sweep::rows && s.rowsTaken()==energy::Sweep::rows+10);
        assert(s.peak(0,0)==-90+int((energy::Sweep::rows+9)%5) && s.agoMs(energy::Sweep::rows-1)==(energy::Sweep::rows-1)*10);
    }
    {   // The quiet is where a quarter of the places lie, whatever stands on the rest; levels are told over it.
        energy::Sweep s;
        for(uint32_t r=0;r<20;++r)row(s,r*100,5,8,-48);
        assert(s.quiet()==-98 && s.over(-48)==50 && s.over(-98)==0 && s.over(-110)==0 && s.over(-20)==energy::span);
        // One network's width, with an end on both sides: Wi-Fi channel 6, from any of its places.
        for(int i=5;i<=8;++i)assert(s.channel(i)==6);
        assert(s.channel(2)==0 && s.loudest()>=5 && s.loudest()<=8);
        assert(s.busyOver(2430,2445)==100 && s.busyOver(2405,2420)==0 && s.busy(6)==100 && s.busy(0)==0);
    }
    {   // Channels 1 and 11 by their four places; the band's own edge is an end.
        energy::Sweep s;
        for(uint32_t r=0;r<20;++r)row(s,r*100,0,3,-55);
        assert(s.channel(0)==1 && s.channel(3)==1);
        s.clear();for(uint32_t r=0;r<20;++r)row(s,r*100,10,13,-60);
        assert(s.channel(11)==11);
    }
    {   // A narrow thing has no channel, nor have five places alike; and one narrow place is not a busy channel.
        energy::Sweep s;
        for(uint32_t r=0;r<20;++r)row(s,r*100,9,9,-52);
        assert(s.loudest()==9 && s.channel(9)==0 && s.busy(9)==100 && s.busyOver(2430,2450)==0);
        s.clear();for(uint32_t r=0;r<20;++r)row(s,r*100,4,8,-52);
        assert(s.channel(6)==0);
    }
    {   // All quiet: nothing is loudest. Busy for half the rows is half.
        energy::Sweep s;
        for(uint32_t r=0;r<20;++r)row(s,r*100);
        assert(s.loudest()==-1 && s.channel(4)==0);
        for(uint32_t r=20;r<40;++r)row(s,r*100,5,8,-48);
        assert(s.busyOver(2430,2445)==50);
    }
    {   // A network heard in some rows only, each place in its own: still one channel, by each place's loudest of late.
        energy::Sweep s;
        for(uint32_t r=0;r<32;++r){for(int i=0;i<energy::places;++i)s.add(i,i>=5 && i<=8 && (r+unsigned(i))%3==0?-50+i%2:-98);assert(s.close(r*100));}
        assert(s.channel(6)==6);
    }
    {   // The page as an application.
        const skateboard::Size size{800,418};
        auto room=std::make_unique<EnergyRoom>();skateboard::Input input;
        EnergyApp app(input,size,*room);
        const auto theme=skateboard::sized(lookout::nightOwl,{800,480});
        app.open(theme,lookout::heatChoices[0]);
        assert(app.wanted() && !app.tick(0));
        const auto frame=[&](skateboard::Size at) {
            std::vector<uint16_t> pixels(std::size_t(at.width)*at.height+64,0xDEAD);     // And a margin nothing may write in.
            app.resized(at);app.beginFrame();
            skateboard::RasterPainter p(pixels.data(),at.width,0,at.height);app.paint(p,at,theme);
            for(std::size_t i=std::size_t(at.width)*at.height;i<pixels.size();++i)assert(pixels[i]==0xDEAD);
            return pixels;
        };
        frame(size);                                                 // LISTENING: no row yet.
        for(uint32_t r=0;r<250;++r){for(int i=0;i<energy::places;++i)app.reading(i,i>=5 && i<=8?-48:-98);app.rowOver(r*125);}
        assert(app.tick(0) && !app.tick(0));                         // A new row is said once.
        const auto drawn=frame(size);
        const auto l=EnergyPage::layout(size);
        // The front row's loud places stand over its quiet ones: not paper where channel 6 is, paper where 2480 MHz is.
        const auto at=[&](int x,int y){return drawn[std::size_t(y*size.width+x)];};
        const int loudX=l.left+6*l.pitch+l.pitch/2,quietX=l.left+15*l.pitch+l.pitch/2,y=l.plot.y+l.plot.h-40;
        assert(at(loudX,y)!=at(quietX,y));
        frame({480,258});frame({320,418});                           // A handheld's sizes: nothing written outside.
        app.resized(size);
        // A finger on the plots picks its place; HOLD stops the asking; CLEAR forgets the hold line and the pick.
        const skateboard::Action pick=app.dispatch({skateboard::PointerPhase::Down,{l.left+9*l.pitch+3,l.plot.y+20},input.generation()},true);
        assert(pick==EnergyApp::PlaceBase+9);app.perform(pick);assert(app.state().chosen==9);
        assert(EnergyPage::placeAt(size,{l.left-1,l.plot.y+20})==-1 && EnergyPage::placeAt(size,{l.left+3,l.header.h-1})==-1);
        app.perform(EnergyPage::Hold);assert(!app.wanted() && app.state().paused);
        app.perform(EnergyPage::Hold);assert(app.wanted());
        assert(app.sweep().held(6)==-48);
        app.perform(EnergyPage::Forget);assert(app.forgets()==1 && app.sweep().held(6)==energy::unheard && app.state().chosen==-1);
        app.trouble("NO ENERGY READING");assert(!app.wanted());frame(size);
        app.trouble(nullptr);
        app.open(theme,lookout::heatChoices[6]);assert(!app.sweep().rowsFilled() && app.wanted());   // Opened again: empty, live.
    }
    {   // One pass to a turn, whatever a pass's length and however often the loop comes round: as many passes as
        // the arbiter counts turns, the radio never away longer than one pass and a loop pass, a rest of 60 ms
        // or more before the next. (Two passes in one turn had it away 72 ms: found in review, 2026-12-25.)
        namespace own=lookout::ownradio;
        for(const uint32_t passMs:{12u,24u,36u,39u,48u})for(const uint32_t loopMs:{1u,2u,5u,10u,30u,45u}) {
            // As the firmware: the arbiter is told a guest has the radio from the loop pass after a pass begins
            // until the loop pass after the loop has seen it over, so it sees every pass, however short.
            own::Arbiter arbiter(1);energy::Taker taker;
            bool guest=false,working=false,up=false;uint32_t until=0,lastEnd=0,least=~0u;bool ended=false;
            for(uint32_t now=0;now<30000;now+=loopMs) {
                if(working && now>=until){working=false;lastEnd=until;ended=true;}         // The task's own doing, between loop passes.
                own::Ask ask;ask.turns=true;
                const own::Want want=arbiter.step(ask,now,guest?0:1);
                if(guest && !working)guest=false;
                if(taker.step(true,true,want.use==own::Use::Turn,working,up)==energy::Taker::Do::Pass) {
                    if(ended)least=std::min(least,now-lastEnd);
                    guest=working=true;up=true;until=now+passMs;
                }
            }
            const auto& c=arbiter.counts();
            assert(taker.counts().passes>20);
            assert(c.turns+c.holds==taker.counts().passes || c.turns+c.holds+1==taker.counts().passes);   // The last may not have been seen away yet.
            assert(c.longestMs<=passMs+2*loopMs && least>=60);
            if(loopMs<40)assert(c.holds==0);                                                // Seen later than a turn's time, it is counted as a hold.
            if(passMs+3*loopMs<40)assert(taker.counts().keptToOne>0);                        // Time was left, and was left alone.
        }
        // HOLD and a kept radio: nothing begun. The page left with the driver on: switched off once the task is free.
        energy::Taker t;using Do=energy::Taker::Do;
        assert(t.step(true,false,true,false,true)==Do::Nothing && t.step(true,true,false,false,true)==Do::Nothing);
        assert(t.step(true,true,true,false,false)==Do::Pass && t.step(true,true,true,true,true)==Do::Nothing && t.step(true,true,true,false,true)==Do::Nothing);
        assert(t.counts().passes==1 && t.counts().keptToOne==1);
        assert(t.step(false,false,false,true,true)==Do::Nothing && t.step(false,false,false,false,true)==Do::Down && t.step(false,false,false,false,false)==Do::Nothing);
        assert(t.step(true,true,false,false,false)==Do::Nothing && t.step(true,true,true,false,false)==Do::Pass);   // Opened again: a new turn, a pass.
        assert(energy::Taker::first(0,16)==0 && energy::Taker::first(17,16)==1);
    }
    std::puts("manager spectrum: rows, quiet, busy, channel, the page and its buttons, one pass to a turn");
    return 0;
}
