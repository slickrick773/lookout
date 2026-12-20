// FIND: the figures one device's readings give.
#include "finder.h"
#include <cassert>
#include <cstdio>
int main() {
    using lookout::Finder;using T=Finder::Trend;
    Finder f;
    assert(!f.heard(0) && f.now(0)==0 && f.trend(0)==T::None && f.bestDbm()==0);
    // Ten a second at -70 for five seconds: steady, now -70, best -70.
    uint32_t t=1000;
    for(int i=0;i<50;++i,t+=100)f.add(-70,t);
    assert(f.heard(t) && f.now(t)==-70 && f.trend(t)==T::Steady && f.bestDbm()==-70);
    // One odd frame does not move it.
    f.add(-40,t);t+=100;for(int i=0;i<4;++i,t+=100)f.add(-70,t);
    assert(f.now(t)==-70);
    // Walking closer: -70 to -60 over two seconds reads WARMER, and the best follows.
    for(int i=0;i<30;++i,t+=100)f.add(static_cast<int8_t>(-70+i/3),t);
    assert(f.trend(t)==T::Warmer && f.now(t)>=-62 && f.bestDbm()>=-62 && f.bestAgeMs(t)<300);
    // Then away: COLDER, and the best stays where it was.
    const int best=f.bestDbm();
    for(int i=0;i<40;++i,t+=100)f.add(static_cast<int8_t>(-60-i/3),t);
    assert(f.trend(t)==T::Colder && f.bestDbm()>=best && f.bestAgeMs(t)>=3000);
    // Not a reading: ignored.
    const uint32_t before=f.readings();f.add(0,t);f.add(5,t);assert(f.readings()==before);
    // Nothing for three seconds: lost.
    assert(f.heard(t+2800) && !f.heard(t+3100) && f.now(t+3100)==0 && f.trend(t+3100)==T::None);
    // The trace: thirty seconds, oldest first, the strongest of each half second, gaps empty.
    Finder g;g.add(-80,10000);g.add(-75,10200);g.add(-60,12000);
    auto tr=g.trace(12100);
    assert(tr[59]==-60 && tr[55]==-75 && tr[56]==0 && tr[0]==0);
    tr=g.trace(12100+29000);assert(tr[1]==-60 || tr[0]==-60);
    tr=g.trace(12100+31000);for(auto v:tr)assert(v==0);       // All of it older than thirty seconds.
    assert(Finder::level(-95)==0 && Finder::level(-45)==100 && Finder::level(-70)==50 && Finder::level(0)==0);
    std::printf("finder: now, trend, best, trace and lost from one device's readings\n");
}
