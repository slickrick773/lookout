#pragma once
// SCAN PLAN on the move, on a board with no GPS of its own. The rule is the handheld's (scan_pace_auto.h):
// while a drive is being recorded and the positions say the holder is going faster than a run, the scan is
// given BALANCE whatever is set, and the setting again two minutes after the last fast stretch; BALANCE is
// that already and CUSTOM is left as chosen. Here the positions are the followed handheld's, as it says them
// by radio once a second, and the drive is the one this board records of that handheld's. What comes out is
// the plan in force: what the nodes are dealt from their next Hello (manager_deal.h, node_scan_plan.h), and
// what DRIVE says of it (DriveReport's pace and paceAuto).
//
// A place is timed by when it was fixed, not by when this board looked: the handheld says how old its place
// was when it spoke, and a word can be up to a second old when this board looks at it, which over a stretch
// of five seconds would be most of a speed. A place three seconds old or more is no place to judge by (the
// handheld's own limit for its receiver's), and a word looked at twice is one place, not two.
// Pure: no radio, no clock. One caller, about once a second.
#include "scan_pace_auto.h"
#include "skateboard/core/node_link.h"
#include <cstdint>
namespace lookout::manager {
class Pace {
public:
    static constexpr uint32_t freshMs=3000;
    struct Now {uint8_t pace=255;bool automatic=false;};    // DriveReport's pace and paceAuto.
    // `chosen`: SCAN PLAN as the page has it. `hand`: a handheld is followed now; `sinceMs`: how long ago its
    // last word was heard; `said`: that word. `recording`: a drive is being recorded.
    Now step(uint8_t chosen,bool hand,uint32_t sinceMs,const skateboard::core::nodelink::PositionNow& said,bool recording,uint32_t nowMs) {
        namespace link=skateboard::core::nodelink;
        const uint32_t old=sinceMs+said.ageTenths*100u;
        if(hand && (said.marks&link::HasFix) && old<freshMs) {
            const uint32_t fixedMs=nowMs-old;
            if(!placed_ || static_cast<int32_t>(fixedMs-fixedMs_)>0) {
                placed_=true;fixedMs_=fixedMs;++places_;
                move_.at(link::degreesOf(said.latitudeE7),link::degreesOf(said.longitudeE7),fixedMs);
            }
        }
        Now now;
        now.pace=move_.pace(chosen,recording,nowMs);now.automatic=now.pace!=chosen%wifidwell::Count;
        return now;
    }
    bool fast(uint32_t nowMs) const {return move_.fast(nowMs);}   // Going faster than a run, or was within two minutes.
    uint32_t places() const {return places_;}                   // Places taken, since a start.
private:
    wifidwell::OnTheMove move_;
    uint32_t fixedMs_=0,places_=0;bool placed_=false;
};
}
