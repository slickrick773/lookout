// SHARE POSITION: what the board says of where it is. Made-up places, all within a degree of nought, and made-up times.
#include "position_say.h"
#include <cassert>
#include <cstdio>
#include <cstring>
int main() {
    namespace say=lookout::positionsay;namespace link=skateboard::core::nodelink;
    using skateboard::gps::Position;
    static_assert(say::daysTo(1970,1,1)==0 && say::daysTo(2000,3,1)==11017 && say::daysTo(2024,2,29)==19782 && say::daysTo(2026,12,23)==20810,"the calendar");
    const uint8_t node[3]{0xA1,0xB2,0xC3};uint8_t frame[link::maxFrame]{};
    {   // A fix, a date and a recording: all marked, and the frame reads back what went in.
        Position p;p.heard=true;p.fix=true;p.latitude=0.5000001;p.longitude=-0.2500002;p.ageMs=340;p.satellites=11;p.hdop=0.94f;
        p.dated=true;p.year=2026;p.month=12;p.day=23;p.hour=18;p.minute=30;p.second=5;
        const auto now=say::make(p,{1234,567,70000,12,true},41);
        assert(now.marks==(link::HasFix|link::HasTime|link::Recording));                       // No speed and no course: the receiver said neither.
        {   // Said: ten metres a second on 271.5 degrees, and it reads back from the frame. A speed alone marks the speed alone.
            Position q=p;q.speedSaid=true;q.speedMps=10.0f;q.courseSaid=true;q.courseDegrees=271.5f;
            const auto moving=say::make(q,{},1);
            assert((moving.marks&(link::HasSpeed|link::HasCourse))==(link::HasSpeed|link::HasCourse) && moving.speedCms==1000 && moving.courseCdeg==27150);
            uint8_t out[link::positionSize];link::PositionNow back;
            const std::size_t size=link::writePosition(out,sizeof out,0,node,moving);
            assert(size && link::readPosition(out,size,back) && back.speedCms==1000 && back.courseCdeg==27150 && (back.marks&link::HasCourse));
            q.courseSaid=false;const auto still=say::make(q,{},2);assert((still.marks&link::HasSpeed) && !(still.marks&link::HasCourse) && still.courseCdeg==0);
            q.fix=false;assert(!(say::make(q,{},3).marks&(link::HasSpeed|link::HasCourse)));          // Without a fix, neither.
        }
        assert(now.latitudeE7==5000001 && now.longitudeE7==-2500002 && now.ageTenths==3 && now.satellites==11 && now.hdopTenths==9);
        assert(now.utc==20810u*86400u+18*3600+30*60+5 && now.sequence==41);
        assert(now.networks==1234 && now.bluetooth==567 && now.alerts==65535 && now.nodes==12);  // Alerts held at what two bytes say.
        const std::size_t n=link::writePosition(frame,sizeof frame,0,node,now);assert(n==link::positionSize);
        link::PositionNow back;assert(link::readPosition(frame,n,back) && back.latitudeE7==now.latitudeE7 && back.utc==now.utc && back.marks==now.marks);
    }
    {   // No fix: no place leaves the board, though the receiver still holds its last one.
        Position p;p.heard=true;p.fix=false;p.latitude=0.5;p.longitude=-0.5;p.ageMs=9000;p.satellites=0;
        const auto now=say::make(p,{5,6,0,0,false},7);
        assert(now.marks==0 && now.latitudeE7==0 && now.longitudeE7==0 && now.ageTenths==0 && now.utc==0 && now.networks==5 && now.bluetooth==6 && now.sequence==7);
        const std::size_t n=link::writePosition(frame,sizeof frame,0,node,now);assert(n==link::positionSize);
        for(std::size_t i=1;i<=9;++i)assert(frame[link::headerSize+i]==0);
    }
    {   // What could not be a place or a time is not marked.
        Position p;p.fix=true;p.latitude=91;p.longitude=0;assert(!(say::make(p,{},0).marks&link::HasFix));
        p.latitude=0;p.longitude=-180.5;assert(!(say::make(p,{},0).marks&link::HasFix));
        p.longitude=180;p.latitude=-90;p.ageMs=60000;
        {const auto now=say::make(p,{},0);assert((now.marks&link::HasFix) && now.latitudeE7==-link::latitudeMostE7 && now.longitudeE7==link::longitudeMostE7 && now.ageTenths==255);}
        p.dated=true;p.year=2019;p.month=12;p.day=31;assert(!(say::make(p,{},0).marks&link::HasTime));        // A receiver that has not found the year.
        p.year=2026;p.month=13;assert(!(say::make(p,{},0).marks&link::HasTime));
        p.month=2;p.day=1;p.hour=24;assert(!(say::make(p,{},0).marks&link::HasTime));
        p.hour=0;assert(say::make(p,{},0).utc==static_cast<uint32_t>(say::daysTo(2026,2,1))*86400u);
        p.year=2107;assert(!(say::make(p,{},0).marks&link::HasTime));                                          // Past what four bytes hold.
        p.dated=false;p.year=2026;assert(say::make(p,{},0).utc==0);
        p.hdop=0;assert(say::make(p,{},0).hdopTenths==0);p.hdop=0.04f;assert(say::make(p,{},0).hdopTenths==0);
        p.hdop=30;assert(say::make(p,{},0).hdopTenths==255);p.hdop=1.26f;assert(say::make(p,{},0).hdopTenths==13);
    }
    std::printf("position say: a fix, a date and counts into the frame; no fix, no place; what could not be so is not marked\n");
}
