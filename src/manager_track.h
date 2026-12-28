#pragma once
// A manager's track of a drive: the handheld's own file (src/gpx_track.h), a line for each point, by the
// handheld's own rule for which places become points (its Gate: the first, then one each time the place has
// moved five metres, and no more than one a second). So the tools that read a handheld's track read this one.
//
// The board has no receiver. A point is a place the followed handheld said in a Position frame, with a fix
// and the time, exactly as it said it: never a place carried forward along its course, as a row's place may
// be (manager_record.h). So against the handheld's own track this one lacks:
//   - the height: the frame carries none, so no point has an <ele>;
//   - the points between frames heard: a handheld that sweeps the channels itself is away from the meeting
//     channel for a pass of six seconds and more, and nothing is known of the way in between. The line is
//     drawn straight across;
//   - the receiver's own second: the time is the handheld's clock when it sent the frame, which may be up
//     to the frame's age later than the fix.
// The satellites and the spread are the frame's, left out when it did not say them.
// Pure: no card, no clock, no radio. One caller. Counts only.
#include "gpx_track.h"
#include "manager_record.h"
#include <cstddef>
#include <cstdint>
namespace lookout::manager {
class Track {
public:
    // Places said; of them without a fix and the time; held back by the rule; points the card's task took;
    // points it did not.
    struct Counts {uint32_t said=0,noFix=0,held=0,points=0,notWritten=0;};
    static constexpr std::size_t lineRoom=176;                 // The handheld's own room for a point.
    // A new drive: the next place is its first point.
    void began() {gate_.clear();counts_={};metres_=0;any_=false;}
    // A place the followed handheld said. `write(text,length)` says whether the line was kept. True for a point.
    template<class Write> bool said(const skateboard::core::nodelink::PositionNow& p,uint32_t nowMs,Write write) {
        namespace nl=skateboard::core::nodelink;
        ++counts_.said;
        if((p.marks&(nl::HasFix|nl::HasTime))!=(nl::HasFix|nl::HasTime)){++counts_.noFix;return false;}
        const double latitude=p.latitudeE7/1e7,longitude=p.longitudeE7/1e7;
        if(!gate_.worth(latitude,longitude,nowMs)){++counts_.held;return false;}
        skateboard::core::wigle::Stamp when;Record::civil(p.utc,when);
        gpx::Point point;
        point.latitude=latitude;point.longitude=longitude;
        point.year=when.year;point.month=when.month;point.day=when.day;point.hour=when.hour;point.minute=when.minute;point.second=when.second;
        point.satellites=p.satellites;point.hdop=p.hdopTenths/10.0f;
        char text[lineRoom];
        const std::size_t length=gpx::format(text,sizeof text,point);
        if(!length || !write(static_cast<const char*>(text),length)){++counts_.notWritten;return false;}
        if(any_)metres_+=gpx::Gate::metresApart(latitude_,longitude_,latitude,longitude);
        any_=true;latitude_=latitude;longitude_=longitude;++counts_.points;
        return true;
    }
    // How far the points go, one to the next, as the handheld adds its own up.
    uint32_t metres() const {return static_cast<uint32_t>(metres_);}
    const Counts& counts() const {return counts_;}
private:
    gpx::Gate gate_;Counts counts_;double metres_=0,latitude_=0,longitude_=0;bool any_=false;
};
}
