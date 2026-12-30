#pragma once
// The way a board has driven, from its own GPS, for the map under DRIVE (manager_way.h): of a recording, the points its
// track gets; with none, only where the board is. A finished drive's way stays beside its figures until the board
// has left the place it ended at.
#include "drive_route.h"
namespace lookout::drives {
struct DrivenWay {
    static constexpr double leftM=150;                         // So far from its end, and the finished drive has been left.
    Route route;
    DrivenWay() {route.clear();}
    // A recording has begun: the way begins anew, where the board was last known to be. That is not forgotten for want of a
    // fix. Or it has ended, and its way stays.
    void recorded(bool on) {
        if(on){const auto last=route.last;const bool any=route.any;route.clear();route.last=last;route.any=any;}
        finished_=!on && route.pointCount;                     // With no point there is no way to keep.
    }
    // A point the track has taken, and how far it is from the one before. Long without one, and far off when it came: the
    // way between is not known (as drive_summary.h reads the track back).
    void tracked(double north,double east,double metres,uint32_t nowMs) {
        route.point(north,east,metres>150 && nowMs-trackedAt_>10000);trackedAt_=nowMs;
    }
    // Where the board is now: the way's newest place. True if that is a step of `showsM` from what was last drawn.
    bool placed(double north,double east,bool recording,double showsM) {
        const Route::Point at{Route::millionths(north),Route::millionths(east),false};
        const bool first=!route.any;
        if(!first && at.north==route.last.north && at.east==route.last.east)return false;
        bool gone=false;
        if(!recording) {
            if(finished_ && !first && Route::apart(route.last,at)<leftM)return false;
            gone=route.pointCount!=0;finished_=false;route.clear();
        }
        route.last=at;route.any=true;
        return first || gone || Route::apart(drawn_,at)>=showsM;
    }
    void drawn() {drawn_=route.last;}
    bool finished() const {return finished_;}                  // The way is that of a drive that is over, and its newest place that drive's end.
private:
    Route::Point drawn_{};uint32_t trackedAt_=0;bool finished_=false;
};
}
