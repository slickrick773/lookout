#pragma once
// Whether the 4.3" board is about to pass a mapped plate reader or city camera: the handheld's own rule (reader_ahead.h), asked of the place
// DRIVE's map has this board at. It has no GPS, so that is where the handheld it follows last said it was, and about half of
// what that says is heard here, with some seconds of silence at a time. A place is therefore good for ten seconds and not
// three, carried on by its speed and course; after a turn in one of those silences a reader can be told late, or not. With no
// handheld heard, or one with no fix, nothing is told.
#include "manager_page.h"
#include "reader_ahead.h"
#include <algorithm>
namespace lookout::manager {
inline constexpr uint32_t aheadFreshMs=Heard::otherFreshMs;
inline ReaderAhead::Fix aheadFix(const Heard& hand,uint32_t nowMs) {
    ReaderAhead::Fix fix;const auto& p=hand.last();
    if(!hand.any() || !(p.marks&link::HasFix))return fix;
    fix.good=true;fix.north=link::degreesOf(p.latitudeE7);fix.east=link::degreesOf(p.longitudeE7);
    fix.ageMs=std::min(hand.sinceMs(nowMs),aheadFreshMs)+p.ageTenths*100u;      // Its own age as it was said, too.
    fix.speedSaid=p.marks&link::HasSpeed;fix.mps=p.speedCms/100.0;
    fix.courseSaid=p.marks&link::HasCourse;fix.degrees=p.courseCdeg/100.0;
    return fix;
}
}
