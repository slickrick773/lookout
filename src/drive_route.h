#pragma once
#include "skateboard/core/device_kinds.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
// Where a saved drive went, and where on it something on the alert list was heard: what the
// saved drive's TRACK page draws. Made by the same reading that counts the drive
// (drive_summary.h), from the drive's own two files, so a drive from before this page has it too.
//
// Not a map of every network: that was built and taken out. Only
// what the watch list tells at once is marked, by the list as it is today: a maker added since the
// drive is found in it. The sightings file carries an address, a name and a maker number, so what is known
// by a Bluetooth service alone, and what is told only for staying near, is not marked here.
namespace lookout::drives {

// One sighting as its file has it.
struct Heard {const uint8_t* address;bool bluetooth;const char* name;uint16_t company;};

// The entry that would tell of it at once, or zero. The file does not say that a Bluetooth address
// is a random one, as the radio does; one that begins as a watched maker's would be marked.
// The holder's own list goes first, as it does on the air; the file has an underscore for a comma, a quote and
// whatever could not be printed. That a Bluetooth name was a shortened one it does not say.
inline uint16_t toldBy(const skateboard::core::Watchlist& list,const Heard& h) {
    using skateboard::core::OwnEntry;
    if(list.own && (list.own->address(h.address) || list.own->name(h.bluetooth?OwnEntry::Ble:OwnEntry::Wifi,h.name,{h.bluetooth?skateboard::core::bleNameMost:0,false,true})))
        return list.ownNumber();
    const uint16_t address=list.match(h.address);
    const uint16_t other=h.bluetooth?list.matchBle(h.company,h.name):list.matchName(h.name);
    const uint16_t which=list.stronger(other,address)?other:address;
    return which && list.tier(which)!=skateboard::core::watchCorroborate && !list.alertAfterMinutes(which)?which:0;
}

// Whether that is the holder's own list alone: Lookout's would not have told of it.
inline bool hisAlone(skateboard::core::Watchlist list,const Heard& h,uint16_t which) {
    if(!list.isOwn(which))return false;
    list.own=nullptr;return !toldBy(list,h);
}

struct Route {
    struct Point {int32_t north,east;bool gap;};               // Millionths of a degree. Gap: nothing is known of the way here.
    struct Mark {
        int32_t north,east;                                    // Where it was loudest.
        uint16_t watch;                                        // Its entry in the watch list.
        uint8_t address[6];bool bluetooth;int8_t signal;       // dBm, the loudest.
        uint16_t rows;                                         // Rows it has in the file.
        char first[6],name[21];                                // "21:57", UTC. The name's beginning; empty: none given.
        bool his;                                              // On the holder's own list alone, by every row so far.
    };
    static constexpr std::size_t mostPoints=512,mostMarks=32;
    Point points[mostPoints];std::size_t pointCount;
    Point last;bool any;                                       // The newest point, kept or not: the line ends there.
    Mark marks[mostMarks];std::size_t markCount;bool more;     // More were met than there is room for.
    double spacing;                                            // Metres a point must be from the last one kept.
    bool gapWaiting;

    void clear() {pointCount=markCount=0;any=more=gapWaiting=false;spacing=0;last={};}
    static int32_t millionths(double degrees) {return static_cast<int32_t>(std::lround(degrees*1e6));}
    static double apart(const Point& a,const Point& b) {
        const double north=(b.north-a.north)*.11132,east=(static_cast<double>(b.east)-a.east)*.11132*std::cos(a.north*1e-6*3.14159265358979323846/180);
        return std::sqrt(north*north+east*east);
    }
    // The points in order. With the room full every other one goes, and they are taken half as often from then on.
    void point(double north,double east,bool gap) {
        const Point p{millionths(north),millionths(east),gap};
        last=p;gapWaiting|=gap;
        if(any && !gap && pointCount && apart(points[pointCount-1],p)<spacing)return;
        any=true;
        if(pointCount==mostPoints) {
            std::size_t kept=1;bool lost=false;                // A gap lost with its point goes to the next one kept.
            for(std::size_t i=1;i<pointCount;++i) {
                if(i%2){lost=points[i].gap;continue;}
                points[kept]=points[i];points[kept].gap|=lost;lost=false;++kept;
            }
            gapWaiting|=lost;pointCount=kept;spacing=spacing<5?10:spacing*2;
        }
        points[pointCount]=p;
        points[pointCount].gap=gapWaiting && pointCount>0;
        ++pointCount;
        gapWaiting=false;
    }
    // `his`: hisAlone(). With the room full the first ones stand, but the last of the holder's makes way for one of Lookout's own.
    void heard(const Heard& h,uint16_t which,double north,double east,int signal,const char* when,bool his=false) {
        for(std::size_t i=0;i<markCount;++i) {
            auto& m=marks[i];
            if(m.bluetooth!=h.bluetooth || std::memcmp(m.address,h.address,6))continue;
            if(m.rows!=UINT16_MAX)++m.rows;
            m.his=m.his && his;
            if(!m.name[0])std::snprintf(m.name,sizeof m.name,"%.20s",h.name);
            if(signal>m.signal){m.signal=static_cast<int8_t>(signal);m.north=millionths(north);m.east=millionths(east);m.watch=which;}
            return;
        }
        if(markCount==mostMarks) {
            more=true;std::size_t gives=markCount;
            while(!his && gives && !marks[gives-1].his)--gives;
            if(his || !gives)return;
            for(;gives<markCount;++gives)marks[gives-1]=marks[gives];
            --markCount;
        }
        auto& m=marks[markCount++];
        m={};m.north=millionths(north);m.east=millionths(east);m.watch=which;m.his=his;m.bluetooth=h.bluetooth;m.signal=static_cast<int8_t>(signal);m.rows=1;
        std::memcpy(m.address,h.address,6);std::snprintf(m.first,sizeof m.first,"%.5s",when);std::snprintf(m.name,sizeof m.name,"%.20s",h.name);
    }
};
}
