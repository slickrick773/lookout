// SCAN PLAN on the move: BALANCE while a drive is recorded at a car's speed, whatever is set, and back afterwards.
#include "scan_pace_auto.h"
#include <cassert>
#include <cstdio>
using namespace lookout::wifidwell;
namespace {
// Positions a second apart going north at `mps` from `ms` for `seconds`; returns the time after.
uint32_t go(OnTheMove& m,double& north,double mps,uint32_t ms,int seconds,double wobble=0) {
    for(int i=0;i<seconds;++i,ms+=1000){north+=mps;m.at(41.0+(north+(i%2?wobble:-wobble))/111320.0,-87.0,ms);}
    return ms;
}
}
int main() {
    {   // A drive: LINGER and EVEN become BALANCE ten seconds in; BALANCE and CUSTOM stay; not recording, nothing changes.
        OnTheMove m;double north=0;uint32_t ms=1000;
        ms=go(m,north,13.0,ms,8);
        assert(!m.fast(ms) && m.pace(Linger,true,ms)==Linger);                   // One stretch is not yet a drive.
        ms=go(m,north,13.0,ms,8);
        assert(m.fast(ms) && m.pace(Linger,true,ms)==Balance && m.pace(Even,true,ms)==Balance);
        assert(m.pace(Balance,true,ms)==Balance && m.pace(Custom,true,ms)==Custom);
        assert(m.pace(Linger,false,ms)==Linger && m.pace(Even,false,ms)==Even);
        // A red light of a minute and a half: still BALANCE. Linger for good: back to the setting.
        ms=go(m,north,0,ms,90,2.0);
        assert(m.pace(Linger,true,ms)==Balance);
        ms=go(m,north,13.0,ms,15);
        ms=go(m,north,0,ms,125,2.0);
        assert(!m.fast(ms) && m.pace(Linger,true,ms)==Linger);
    }
    {   // A walk and a run are not a drive, nor is a position that wanders while standing.
        OnTheMove walk;double north=0;uint32_t ms=go(walk,north,1.5,1000,300);
        assert(!walk.fast(ms));
        OnTheMove run;north=0;ms=go(run,north,4.0,1000,300);
        assert(!run.fast(ms));
        OnTheMove stood;north=0;ms=go(stood,north,0,1000,300,8.0);
        assert(!stood.fast(ms));
    }
    {   // One jump of the position is not a drive; nor is a gap in the positions with a long way covered meanwhile.
        OnTheMove m;double north=0;uint32_t ms=go(m,north,0,1000,20);
        north+=80;ms=go(m,north,0,ms,20);                                        // 80 m at once, then still.
        assert(!m.fast(ms));
        north+=5000;ms+=60000;ms=go(m,north,0,ms,20);                            // A minute without positions, 5 km on.
        assert(!m.fast(ms));
        north+=3000;ms=go(m,north,0,ms,20);                                      // 3 km in a second: absurd.
        assert(!m.fast(ms));
    }
    {   // City driving, stop and go: 20 s at 9 m/s, 30 s stopped, over and over, stays BALANCE throughout.
        OnTheMove m;double north=0;uint32_t ms=1000;bool held=true;
        for(int block=0;block<12;++block){ms=go(m,north,9.0,ms,20);if(block)held=held && m.pace(Linger,true,ms)==Balance;ms=go(m,north,0,ms,30,1.5);held=held && m.pace(Linger,true,ms)==Balance;}
        assert(held);
    }
    std::puts("scan pace: DRIVING while a drive is recorded at a car's speed, through the red lights, and the setting again after");
}
