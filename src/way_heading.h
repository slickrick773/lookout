#pragma once
// Whether the board is going somewhere, and which way, for what stands at its place on the map (manager_map.h): an
// arrow while it goes and a dot while it stands. From what the GPS says of its own speed and course, and nothing worked
// out: standing, a receiver's course is a guess, so one is taken only at a walk or faster. The figures are design figures.
#include <cmath>
#include <cstdint>
namespace lookout {
class WayHeading {
public:
    static constexpr double goesMps=1.2,standsMps=0.6;         // Going from the first on; standing under the second, once for `stillMs`.
    static constexpr uint32_t stillMs=3000,silentMs=10000;
    static constexpr int ways=32;                              // Of a whole turn, from north by east.
    static constexpr double keepsDegrees=8;                    // A course this near the arrow's own leaves it: half a way is 5.6, and it does not flicker between two.
    // `silent`: so long with no word of it, and it is not known to be going. Longer where the word comes by radio and much of it is missed.
    explicit WayHeading(uint32_t silent=silentMs):silent_(silent) {}
    void forget() {going_=slow_=false;}                        // Another board is spoken of from here on.
    void said(uint32_t nowMs,bool speedSaid,double mps,bool courseSaid,double degrees) {
        if(!speedSaid)return;
        at_=nowMs;
        if(mps>=standsMps)slow_=false;
        else if(!slow_){slow_=true;slowAt_=nowMs;}
        if(mps<goesMps || !courseSaid || !(degrees>=0 && degrees<360))return;
        double off=std::fabs(degrees-way_*360.0/ways);
        if(off>180)off=360-off;
        if(!going_ || off>keepsDegrees)way_=static_cast<int>(degrees*ways/360+0.5)%ways;
        going_=true;
    }
    void step(uint32_t nowMs) {if(going_ && ((slow_ && nowMs-slowAt_>=stillMs) || nowMs-at_>=silent_))going_=false;}
    int way() const {return going_?way_:-1;}                   // -1: standing, or not known.
private:
    uint32_t silent_;bool going_=false,slow_=false;int way_=0;uint32_t at_=0,slowAt_=0;
};
}
