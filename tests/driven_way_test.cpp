// The way driven, for the map under DRIVE (src/driven_way.h). Made-up places.
#include "arduino_names.h"
#include "driven_way.h"
#include <cassert>
#include <cstdio>
using lookout::drives::DrivenWay;using Route=lookout::drives::Route;
namespace {constexpr double metre=1/111320.0;constexpr double shows=4.8;}
int main() {
    {   // With no recording: only where the board is, drawn again for a step that shows and not for a wander.
        DrivenWay w;assert(!w.route.any);
        assert(w.placed(0.5,0.5,false,shows));w.drawn();
        for(int i=0;i<600;++i)assert(!w.placed(0.5+(i%3)*0.3*metre,0.5,false,shows));
        assert(!w.route.pointCount && w.route.any);
        assert(w.placed(0.5+6*metre,0.5,false,shows));w.drawn();
        assert(!w.placed(0.5+6*metre,0.5,false,shows));
    }
    {   // A recording: its points from the first, the ring at the first of them.
        DrivenWay w;w.placed(0.4,0.4,false,shows);w.drawn();w.recorded(true);
        assert(w.route.any && !w.route.pointCount && w.route.last.north==400000);      // No fix since: where it was last known to be.
        for(int i=0;i<40;++i){w.tracked(0.5+i*20*metre,0.5,i?20:0,1000u*i);w.placed(0.5+i*20*metre,0.5,true,shows);}
        assert(w.route.pointCount==40 && w.route.points[0].north==500000 && !w.route.points[1].gap);
        w.tracked(0.52,0.5,400,60000);assert(w.route.points[w.route.pointCount-1].gap);         // Far off after a time without: the way between is not known.
        // Ended, with a fix or without: the way stays, and a parked board's wander does not touch it.
        const auto kept=w.route.pointCount;const auto end=w.route.last;w.recorded(false);w.drawn();
        for(int i=0;i<100;++i)assert(!w.placed(0.52+(i%7)*10*metre,0.5,false,shows));
        assert(w.route.pointCount==kept && w.route.last.north==end.north && w.finished());                // Its end has the flag for as long.
        // Driven away with nothing recorded: only where the board is, and drawn at once.
        assert(w.placed(0.52+200*metre,0.5,false,shows) && !w.route.pointCount && !w.finished());w.drawn();
        assert(!w.placed(0.52+201*metre,0.5,false,shows) && w.placed(0.52+210*metre,0.5,false,shows));
        // Ended with no point at all: nothing to keep, so the board is shown where it is.
        DrivenWay none;none.placed(0.5,0.5,false,shows);none.drawn();none.recorded(true);none.recorded(false);assert(!none.finished());
        assert(none.placed(0.5+20*metre,0.5,false,shows) && none.route.last.north==Route::millionths(0.5+20*metre));
        // Begun again before it was left: the old way is gone.
        DrivenWay again;again.recorded(true);assert(!again.route.any);again.tracked(0.5,0.5,0,1);again.tracked(0.5+30*metre,0.5,30,2000);again.recorded(false);assert(again.finished());again.recorded(true);assert(!again.finished());
        assert(again.route.any && !again.route.pointCount);
        again.tracked(0.5+40*metre,0.5,0,9000);assert(again.route.pointCount==1 && !again.route.points[0].gap);
    }
    std::puts("driven way: begun, ended, left and begun again, with a fix and without: pass");
}
