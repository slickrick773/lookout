// The five minutes of signal an alert's page draws.
#include "alert_trail.h"
#include <cassert>
#include <cstdio>
int main() {
    using T=lookout::AlertTrail;T t;
    assert(t.best(7)==0 && t.line(7,1000)[T::points-1]==0);
    t.add(7,-70,10000);t.add(7,-60,11000);t.add(7,-80,12000);                       // One step: its strongest stays.
    auto l=t.line(7,14000);assert(l[T::points-1]==-60 && l[T::points-2]==0 && t.best(7)==-60);
    t.add(7,-75,10000+4*T::stepMs);l=t.line(7,10000+4*T::stepMs);                  // Unheard for three steps: gaps.
    assert(l[T::points-1]==-75 && !l[T::points-2] && !l[T::points-4] && l[T::points-5]==-60);
    l=t.line(7,10000+44*T::stepMs);for(const auto v:l)assert(!v);                   // Five minutes on, nothing is left; the best is kept.
    assert(t.best(7)==-60);
    t.add(7,0,20000);t.add(7,127,20000);t.add(0,-50,20000);                        // Not readings, and no key.
    for(uint32_t k=100;k<100+T::kept;++k)t.add(k,-50,1000000+k);                    // The table full: the longest unheard made way.
    assert(t.best(7)==0 && t.best(100)==-50 && t.best(100+T::kept-1)==-50);
    std::printf("alert trail: strongest per step, gaps, age and room hold\n");
}
