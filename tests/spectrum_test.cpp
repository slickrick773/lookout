// SPECTRUM's arithmetic against signals made here: the desk has no radio.
#include "spectrum_sweep.h"
#include "spectrum_page.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <complex>
#include <memory>
#include <random>
#include <vector>
using namespace lookout::spectrum;

namespace {
std::mt19937 dice(7);
struct Tone {double mhz,size;};
// What the receiver would give at `center`: the tones in reach, a little noise, its own DC leak.
bool burst(Transform& t,double center,const std::vector<Tone>& tones,double noise=1.5) {
    std::normal_distribution<double> hiss(0,noise);
    std::array<std::complex<double>,burstSamples> s{};
    for(std::size_t i=0;i<s.size();++i) {
        s[i]={hiss(dice)+14,hiss(dice)-9};
        for(const Tone& tone:tones)if(std::abs(tone.mhz-center)<10)
            s[i]+=std::polar(tone.size,2*3.14159265358979*(tone.mhz-center)/sampleMHz*double(i));
    }
    return t.run([&](std::size_t i,int& re,int& im) {
        re=std::clamp(int(std::lround(s[i].real())),-512,511);im=std::clamp(int(std::lround(s[i].imag())),-512,511);
    });
}
void sweepOnce(Sweep& w,Transform& t,const std::vector<Tone>& tones,int bursts=3) {
    bool ended=false;
    while(!ended){for(int i=0;i<bursts;++i){const bool clip=burst(t,w.centerMHz(),tones);w.add(t,clip);}ended=w.next();}
}
std::size_t cellOf(const Band& b,double mhz){return std::size_t((mhz-b.lowMHz)*1000/b.cellKHz);}
}

int main() {
    // Decibels from whole numbers, against the real thing.
    for(uint64_t p=1;p<(uint64_t(1)<<50);p=p*5/4+1)assert(std::abs(tenthsDb(p)-100*std::log10(double(p)))<2.0);

    // The transform against the sum it stands for, on noise and two tones.
    auto owned=std::make_unique<Transform>();Transform& t=*owned;
    {
        std::array<std::complex<double>,burstSamples> s{};std::complex<double> mean=0;
        std::uniform_int_distribution<int> any(-300,300);
        for(auto& v:s){v={double(any(dice)),double(any(dice))};mean+=v;}
        mean/=double(burstSamples);
        assert(!t.run([&](std::size_t i,int& re,int& im){re=int(s[i].real());im=int(s[i].imag());}));
        for(int bin=-256;bin<256;bin+=7) {
            std::complex<double> sum=0;
            for(std::size_t i=0;i<s.size();++i)
                sum+=(s[i]-mean)*(0.5-0.5*std::cos(2*3.14159265358979*double(i)/burstSamples))*std::polar(1.0,-2*3.14159265358979*bin*double(i)/burstSamples);
            const double wanted=100*std::log10(std::norm(sum)*256);                    // Sixteenths, squared.
            if(std::norm(sum)>1e4)assert(std::abs(tenthsDb(t.power(bin))-wanted)<3.0);
        }
        // Full scale does not overflow, and the end stop is told.
        assert(t.run([](std::size_t i,int& re,int& im){re=i%2?511:-512;im=i%2?511:-512;}));
        int loudest=-999;for(int bin=-256;bin<256;++bin)if(loudest==-999 || t.power(bin)>t.power(loudest))loudest=bin;
        assert(loudest==-256);
    }

    // The steps reach every place of both bands.
    for(uint8_t b=0;b<2;++b) {
        Sweep w(b);sweepOnce(w,t,{});
        assert(w.sweeps()==1 && w.rowsFilled()==1 && w.band().steps()==(b?62u:7u));
        for(std::size_t c=0;c<w.band().cells();++c)assert(w.live(c)!=Sweep::unheard && w.live(c)<15);
        assert(w.burstsTaken()==3*w.band().steps() && w.burstsClipped()==0);
    }

    // A tone lands at its own frequency on both sides of a centre, at the edge of two steps, and
    // twice the size is 6 dB more.
    for(uint8_t b=0;b<2;++b)for(double mhz:b?std::vector<double>{5181.3,5500.0,5743.2,5890.2}:std::vector<double>{2402.2,2411.9,2437.3,2462.0,2483.1}) {
        Sweep w(b);sweepOnce(w,t,{{mhz,60}});
        const std::size_t at=cellOf(w.band(),mhz);
        std::size_t best=0;for(std::size_t c=0;c<w.band().cells();++c)if(w.live(c)>w.live(best))best=c;
        assert(best+1>=at && best<=at+1 && w.live(best)>30);
        const int small=w.live(best);
        Sweep louder(b);sweepOnce(louder,t,{{mhz,120}});
        assert(std::abs(int(louder.live(best))-small-6)<=2);
        assert(louder.loudestNear(at>2?at-2:at,4)==best);
    }

    // A pure tone within 80 kHz of a step's centre is not seen (it is taken for the leak); a signal
    // any wider is, by its sides.
    {Sweep w(1);sweepOnce(w,t,{{5744.0,60}});assert(w.live(cellOf(w.band(),5744))<15);}
    {Sweep w(1);sweepOnce(w,t,{{5743.8,40},{5744.0,40},{5744.2,40}});assert(w.live(cellOf(w.band(),5744))>30);}
    // What the receiver leaks at its own centre is no signal: the test's bursts all carry it.
    {Sweep w(0);sweepOnce(w,t,{});for(std::size_t s=0;s<w.band().steps();++s)assert(w.live(cellOf(w.band(),w.band().centerMHz(s)))<15);}

    // Newest row first; what was loud stays held until it is let go; the rows go round.
    {
        Sweep w(0);const std::size_t at=cellOf(w.band(),2437.3);
        sweepOnce(w,t,{{2437.3,80}});sweepOnce(w,t,{});
        assert(w.past(0,at)<15 && w.past(1,at)>30 && w.past(2,at)==Sweep::unheard && w.held(at)>30 && w.live(at)<15);
        w.forgetHeld();assert(w.held(at)==0);
        for(std::size_t i=0;i<Sweep::rows;++i)sweepOnce(w,t,{},1);
        assert(w.rowsFilled()==Sweep::rows);for(std::size_t r=0;r<Sweep::rows;++r)assert(w.past(r,at)<20);
        w.start(1);assert(w.rowsFilled()==0 && w.bandIndex()==1 && w.live(0)==Sweep::unheard);
    }

    // A step the radio missed leaves its places unheard, and the row still ends.
    {
        Sweep w(0);
        for(std::size_t s=0;s<w.band().steps();++s){if(s!=3){const bool c=burst(t,w.centerMHz(),{});w.add(t,c);}w.next();}
        assert(w.sweeps()==1 && w.live(cellOf(w.band(),2442))==Sweep::unheard && w.live(cellOf(w.band(),2412))!=Sweep::unheard);
        for(std::size_t s=0;s<w.band().steps();++s)w.next();                        // Nothing heard at all.
        assert(w.sweeps()==2 && w.live(0)==Sweep::unheard);
    }

    // Steps of a sweep's own, for a radio tuned to Wi-Fi channels alone: every other channel, 10 MHz apart. A
    // tone is found where it is, the two ends of the band no step reaches are unheard, a sweep ends at the plan's
    // last step, and with no plan the band's own steps are taken as before.
    {
        Sweep w(0);
        assert(w.stepCount()==w.band().steps() && w.centerAt(0)==2406 && w.centerAt(6)==2478 && w.centerMHz()==2406);
        w.plan({2412,10,7});
        assert(w.stepCount()==7 && w.centerAt(0)==2412 && w.centerAt(3)==2442 && w.centerAt(6)==2472 && w.centerMHz()==2412);
        std::size_t steps=0;
        for(bool end=false;!end;++steps){const bool c=burst(t,w.centerMHz(),{{2437.3,30},{2456.2,30}});w.add(t,c);end=w.next();}
        assert(steps==7 && w.sweeps()==1 && w.step()==0);
        assert(w.live(cellOf(w.band(),2437.3))>=20 && w.live(cellOf(w.band(),2456.2))>=20 && w.live(cellOf(w.band(),2447.2))<6);
        // Half the way to the next centre is kept either side, and no more: 5 MHz, so the band's ends are unheard.
        assert(w.live(cellOf(w.band(),2406))==Sweep::unheard && w.live(cellOf(w.band(),2478))==Sweep::unheard && w.live(cellOf(w.band(),2407.5))!=Sweep::unheard && w.live(cellOf(w.band(),2476.2))!=Sweep::unheard);
        // Every place is one step's: a tone 7 MHz over a centre is the next step's alone, heard where it is and once.
        {Sweep one(0);one.plan({2412,10,7});
         for(std::size_t s=0;s<7;++s){if(s==1){const bool c=burst(t,one.centerMHz(),{{2419.2,30}});one.add(t,c);}one.next();}
         assert(one.live(cellOf(one.band(),2419.2))>=20 && one.live(cellOf(one.band(),2416.2))==Sweep::unheard && one.live(cellOf(one.band(),2427.5))==Sweep::unheard);}
        w.start(0);assert(w.stepCount()==7 && w.sweeps()==0);                      // A plan outlives start().
        Sweep copy=w;assert(copy.stepCount()==7 && copy.centerAt(1)==2422);        // And goes with a sweep handed to the page.
        w.plan({2412,5,13});assert(w.stepCount()==13 && w.centerAt(12)==2472);
        // The band's ends, for a radio whose filter passes more: heard to 9 MHz below the first centre and above the
        // last and no further, and a tone 8 MHz under the first centre is found.
        w.plan({2412,10,7,9});
        for(bool end=false;!end;){const bool c=burst(t,w.centerMHz(),{{2404.2,30}});w.add(t,c);end=w.next();}
        assert(w.live(cellOf(w.band(),2404.2))>=20 && w.live(cellOf(w.band(),2403.5))!=Sweep::unheard && w.live(cellOf(w.band(),2480.5))!=Sweep::unheard);
        assert(w.live(cellOf(w.band(),2402))==Sweep::unheard && w.live(cellOf(w.band(),2482))==Sweep::unheard);
        w.plan({2412,10,7,200});                                                    // Never past what the samples hold.
        for(bool end=false;!end;){const bool c=burst(t,w.centerMHz(),{});w.add(t,c);end=w.next();}
        assert(w.live(cellOf(w.band(),2402))==Sweep::unheard && w.live(cellOf(w.band(),2403.5))!=Sweep::unheard);
        w.plan({});assert(w.stepCount()==w.band().steps() && w.centerAt(0)==2406);
    }

    // The gain goes down when bursts hit the end stop and creeps back up.
    {
        Gain g;g.limits(80);assert(g.value()==60);
        g.swept(20,4);assert(g.value()==58);g.swept(20,1);assert(g.value()==58);
        for(int i=0;i<8;++i)g.swept(20,0);
        assert(g.value()==59);
        for(int i=0;i<1000;++i)g.swept(20,0);
        assert(g.value()==80);
        for(int i=0;i<100;++i)g.swept(1,1);
        assert(g.value()==0);
    }

    // The page: the front ridge stands where its signal is, the busy channel says so, and the reading
    // follows the loudest until a place is tapped.
    for(const skateboard::Size size:{skateboard::Size{320,480},skateboard::Size{480,320}}) {
        using lookout::SpectrumPage;
        auto w=std::make_unique<Sweep>(0);auto t=std::make_unique<Transform>();auto land=std::make_unique<lookout::SpectrumTerrain>();
        std::vector<Tone> wide;for(double f=2429.1;f<2445;f+=0.7)wide.push_back({f,20});
        for(int s=0;s<20;++s)for(bool end=false;!end;end=w->next())w->add(*t,burst(*t,w->centerMHz(),wide));
        SpectrumPage::State state;SpectrumPage page(*w,state,*land);
        const skateboard::Theme theme=skateboard::sized(*lookout::themeChoices[0].theme,size);
        page.prepare(size,theme);
        const auto l=SpectrumPage::layout(size);
        assert(land->wide()==size.width && land->high()==l.hills.h && l.past.y+l.past.h<=l.reading.y && l.axis.y>=l.hills.y+l.hills.h);
        assert(page.busy(1)==100 && page.busy(0)==0 && page.busy(2)==0);
        const unsigned mhz=w->band().cellMHz(static_cast<std::size_t>(page.shownCell()));assert(mhz>=2428 && mhz<=2446);
        state.chosen=3;assert(page.shownCell()==3);
        struct Paper final:skateboard::Painter {
            std::vector<uint16_t> at;int w,h;Paper(skateboard::Size s):at(std::size_t(s.width*s.height)),w(s.width),h(s.height){}
            void fill(skateboard::Rect r,uint16_t c) override {r=skateboard::intersect(r,{0,0,w,h});for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)at[std::size_t(y*w+x)]=c;}
        } paper(size);
        page.paint(paper,size,theme);
        const int foot=l.hills.y+l.hills.h-6,on=(2437-2400)*size.width/84,off=(2406-2400)*size.width/84;
        assert(paper.at[std::size_t((foot-20)*size.width+on)]!=paper.at[std::size_t((foot-20)*size.width+off)]);
        assert(page.placeAt(size,{on,foot})>=0 && page.placeAt(size,{on,l.reading.y+5})<0);
        for(const auto& hit:{skateboard::Point{10,10},skateboard::Point{l.buttons.x+10,l.buttons.y+10}})assert(page.hits(size).at(hit)!=0);
    }

    // A network on channel 6 whose loudest place lies low in it is still named channel 6: the channel is read at
    // the middle of what is loud, not at the one loudest place (it read "CH 5" on a board, 2026-12-18).
    {
        using lookout::SpectrumPage;
        auto w=std::make_unique<Sweep>(0);auto t=std::make_unique<Transform>();auto land=std::make_unique<lookout::SpectrumTerrain>();
        std::vector<Tone> six;for(double f=2428.1;f<2446;f+=0.4)six.push_back({f,f>2430 && f<2433?26.0:20.0});
        for(int s=0;s<20;++s)for(bool end=false;!end;end=w->next())w->add(*t,burst(*t,w->centerMHz(),six));
        SpectrumPage::State state;SpectrumPage page(*w,state,*land);
        const skateboard::Size size{320,480};page.prepare(size,skateboard::sized(*lookout::themeChoices[0].theme,size));
        const unsigned loudest=w->band().cellMHz(static_cast<std::size_t>(page.shownCell()));
        assert(loudest>=2430 && loudest<=2434 && channelAt(loudest)==5);
        assert(page.shownChannel()==6);
        state.chosen=3;assert(page.shownChannel()==channelAt(w->band().cellMHz(3)));   // A quiet place picked is its own.
    }

    static_assert(channelAt(2412)==1 && channelAt(2437)==6 && channelAt(2462)==11 && channelAt(2400)==0);
    static_assert(channelAt(5180)==36 && channelAt(5320)==64 && channelAt(5500)==100 && channelAt(5745)==149 && channelAt(5825)==165 && channelAt(5400)==0);
    std::puts("spectrum: decibels, transform, steps, places, rows, held levels and gain hold");
}
