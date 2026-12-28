#pragma once
// SHARE POSITION: what this board says of where it is, once a second, to a board that shows the ride
// (Skateboard's Position frame, core/node_link.h). Pure: the receiver's own answer and a few counts in,
// the frame's body out. Nothing here sends. What the receiver has not said is not marked, and a board
// with no fix says no place at all.
#include "skateboard/core/gps/position.h"
#include "skateboard/core/node_link.h"
#include <cstdint>
namespace lookout::positionsay {
namespace link=skateboard::core::nodelink;
struct Counts {
    uint32_t networks=0,bluetooth=0;   // Heard in the last minute, as Home's WI-FI and BLE tiles say.
    uint32_t alerts=0;                 // Of every level, heard in the last minute: Home's HIGH, MED and LOW together.
    uint8_t nodes=0;                   // Working for this board now.
    bool recording=false;
};
// Days from 1970-01-01 to a date of the calendar in use (Howard Hinnant's civil-days arithmetic).
constexpr int64_t daysTo(int year,unsigned month,unsigned day) {
    const int y=month<=2?year-1:year;
    const int era=(y>=0?y:y-399)/400;
    const unsigned yearOfEra=static_cast<unsigned>(y-era*400);
    const unsigned dayOfYear=(153*(month>2?month-3:month+9)+2)/5+day-1;
    const unsigned dayOfEra=yearOfEra*365+yearOfEra/4-yearOfEra/100+dayOfYear;
    return static_cast<int64_t>(era)*146097+static_cast<int64_t>(dayOfEra)-719468;
}
// The receiver's date and time as seconds since 1970, or 0 for one it could not be (before 2020, or past what four bytes hold).
constexpr uint32_t secondsOf(const skateboard::gps::Position& p) {
    if(!p.dated || p.year<2020 || p.month<1 || p.month>12 || p.day<1 || p.day>31 || p.hour>23 || p.minute>59 || p.second>59)return 0;
    const int64_t at=daysTo(p.year,p.month,p.day)*86400+p.hour*3600+p.minute*60+p.second;
    return at>0 && at<=0xFFFFFFFFll?static_cast<uint32_t>(at):0;
}
inline link::PositionNow make(const skateboard::gps::Position& p,const Counts& counts,uint16_t sequence) {
    link::PositionNow out;
    if(p.fix && p.latitude>=-90 && p.latitude<=90 && p.longitude>=-180 && p.longitude<=180) {
        out.marks|=link::HasFix;
        out.latitudeE7=link::degreesE7(p.latitude);out.longitudeE7=link::degreesE7(p.longitude);
        const uint32_t tenths=p.ageMs/100;out.ageTenths=static_cast<uint8_t>(tenths>255?255:tenths);
        // How fast and which way, when the receiver said so: a listener that misses the next few of these
        // can then say where this board has got to.
        if(p.speedSaid && p.speedMps>=0){out.marks|=link::HasSpeed;const float cms=p.speedMps*100+0.5f;out.speedCms=static_cast<uint16_t>(cms>=65535?65535:cms);}
        if(p.courseSaid && p.courseDegrees>=0 && p.courseDegrees<360) {
            out.marks|=link::HasCourse;const uint32_t hundredths=static_cast<uint32_t>(p.courseDegrees*100+0.5f);out.courseCdeg=static_cast<uint16_t>(hundredths>35999?35999:hundredths);
        }
    }
    if(const uint32_t at=secondsOf(p)){out.marks|=link::HasTime;out.utc=at;}
    if(counts.recording)out.marks|=link::Recording;
    out.satellites=p.satellites;
    const float spread=p.hdop*10+0.5f;out.hdopTenths=static_cast<uint8_t>(p.hdop<=0?0:spread>=255?255:spread);
    out.sequence=sequence;
    out.networks=counts.networks;out.bluetooth=counts.bluetooth;
    out.alerts=static_cast<uint16_t>(counts.alerts>65535?65535:counts.alerts);out.nodes=counts.nodes;
    return out;
}
}
