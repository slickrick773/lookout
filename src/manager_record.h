#pragma once
// A manager's record of what nodes hand it: the handheld's own rows (Skateboard's core/wigle.h), one for a
// network or a Bluetooth device, and the same gate against a row too many (core/record_gate.h). A manager
// with no receiver of its own takes the time and the place from a handheld's Position frames, and records
// while that handheld says it is recording: a row is written only with a place no older than placeGoodMs,
// as the handheld writes none without a fix. No height is in the frame, so a row has none.
// A handheld that sweeps the channels itself is away from the meeting channel for the whole of a pass, six
// seconds and more, and its positions then go unheard. When the handheld said how fast and which way it was
// going, its place is good for ten seconds and is carried forward along that course for as long as it has
// been since: on a straight road right, through a turn off by what the turn took. One that said it is
// standing is good for the ten seconds where it was said. One that said no speed, or a speed and no course,
// keeps the five seconds, since nothing says where it has got to.
// Pure: no card, no clock, no radio. One caller at a time. Counts only.
#include "skateboard/core/node_link.h"
#include "skateboard/core/record_gate.h"
#include "skateboard/core/sightings.h"
#include "skateboard/core/wigle.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class Record {
public:
    static constexpr uint32_t placeGoodMs=5000;        // A place older than this stamps no row,
    static constexpr uint32_t carriedGoodMs=10000;     // or this, of one said with its speed and its course.
    static constexpr uint16_t carriedFromCms=100;      // Slower than this it is taken as standing: its place is used as said.
    static constexpr uint32_t wordGoodMs=30000;        // A handheld silent this long is no longer recording, nor the one listened to.
    struct Counts {uint32_t wifiRows=0,bleRows=0,same=0,noPlace=0,notRecording=0,bad=0,notWritten=0,places=0,otherHands=0,ownRows=0,classicRows=0;};
    Record(skateboard::core::RecordGate::Entry* room,std::size_t slots) : gate_(room,slots) {}
    // A handheld's Position frame. The first handheld heard is the one listened to until it has been silent,
    // or until another says it is recording while this one is not.
    void place(const uint8_t from[3],const skateboard::core::nodelink::PositionNow& p,uint32_t nowMs) {
        const uint8_t recording=skateboard::core::nodelink::Recording;
        const bool another=have_ && std::memcmp(from_,from,3) && nowMs-at_<wordGoodMs;
        if(another && ((now_.marks&recording) || !(p.marks&recording))){++counts_.otherHands;return;}
        if(another)haveFix_=false;                           // Its place, not the first one's.
        std::memcpy(from_,from,3);have_=true;at_=nowMs;now_=p;++counts_.places;
        if((p.marks&fixed)==fixed){fix_=p;fixAt_=nowMs;haveFix_=true;}
        else haveFix_=false;                                 // It says it has no place now: the one from before is not used.
    }
    // Whether a file should be open now: the handheld listened to says it is recording, and said so lately.
    bool wanted(uint32_t nowMs) const {return have_ && nowMs-at_<wordGoodMs && (now_.marks&skateboard::core::nodelink::Recording);}
    // A new file has been opened: every thing is worth a row again.
    void began() {gate_.clear();}
    // The time and place for a row now. False without a place said lately enough.
    bool stamp(uint32_t nowMs,skateboard::core::wigle::Stamp& out) const {
        namespace link=skateboard::core::nodelink;
        const bool standing=(fix_.marks&link::HasSpeed) && fix_.speedCms<carriedFromCms;
        const bool carried=!standing && (fix_.marks&moving)==moving;
        if(!haveFix_ || nowMs-fixAt_>(standing || carried?carriedGoodMs:placeGoodMs))return false;
        civil(fix_.utc+(nowMs-fixAt_)/1000,out);
        out.latitude=fix_.latitudeE7/1e7;out.longitude=fix_.longitudeE7/1e7;out.altitudeM=0;
        if(carried) {
            static constexpr double metresADegree=111320.0,radians=3.14159265358979323846/180.0;
            const double metres=fix_.speedCms/100.0*((nowMs-fixAt_)/1000.0),course=fix_.courseCdeg/100.0*radians;
            const double across=std::cos(out.latitude*radians);
            out.latitude+=metres*std::cos(course)/metresADegree;
            if(across>0.01)out.longitude+=metres*std::sin(course)/(metresADegree*across);
        }
        out.accuracyM=skateboard::core::wigle::accuracyFromHdop(fix_.hdopTenths/10.0f);
        return true;
    }
    // One frame a node handed over. Each row goes to `write(text,length)`, which says whether it was kept.
    template<class Write> void take(const uint8_t* frame,std::size_t length,uint8_t network,uint32_t nowMs,Write write) {
        namespace link=skateboard::core::nodelink;namespace wigle=skateboard::core::wigle;
        link::Header h;
        if(!link::read(frame,length,network,h) || (h.kind!=link::Report && h.kind!=link::Bluetooth && h.kind!=link::Classic))return;
        const bool wifi=h.kind==link::Report,classic=h.kind==link::Classic;
        link::ReportReader networks;link::BluetoothReader devices;link::ClassicReader answers;
        if(wifi?!networks.begin(frame,length):classic?!answers.begin(frame,length):!devices.begin(frame,length)){++counts_.bad;return;}
        wigle::Stamp at;
        const bool recording=wanted(nowMs),placed=recording && stamp(nowMs,at);
        char text[192];
        if(wifi) {
            link::Network n;
            while(networks.next(n)) {
                if(!recording){++counts_.notRecording;continue;}
                if(!placed){++counts_.noPlace;continue;}
                if(!gate_.worth(n.bssid,n.signal,at.latitude,at.longitude)){++counts_.same;continue;}
                char auth[40];
                wigle::authMode(auth,sizeof auth,skateboard::core::securities[n.security%skateboard::core::securities.size()],
                                skateboard::core::ciphers[n.cipher%skateboard::core::ciphers.size()]);
                const int size=wigle::wifiRow(text,sizeof text,n.bssid,n.name,auth,n.channel,n.signal,at);
                if(size>0 && write(text,static_cast<std::size_t>(size)))++counts_.wifiRows;else ++counts_.notWritten;
            }
            if(networks.bad())++counts_.bad;
            return;
        }
        if(classic) {                                        // Bluetooth Classic: a row of its own kind, counted with the Bluetooth rows.
            skateboard::core::ClassicHeard c;
            while(answers.next(c)) {
                if(!recording){++counts_.notRecording;continue;}
                if(!placed){++counts_.noPlace;continue;}
                if(!c.signalKnown || !skateboard::core::bleSignalAvailable(c.signal))continue;   // A later answer may have a strength.
                if(!gate_.worth(c.address,c.signal,at.latitude,at.longitude)){++counts_.same;continue;}
                const int size=wigle::classicRow(text,sizeof text,c.address,c.name,c.signal,at,c.classKnown?c.deviceClass:skateboard::core::noDeviceClass);
                if(size>0 && write(text,static_cast<std::size_t>(size))){++counts_.bleRows;++counts_.classicRows;}else ++counts_.notWritten;
            }
            if(answers.bad())++counts_.bad;
            return;
        }
        skateboard::core::BleHeard d;
        while(devices.next(d)) {
            if(!recording){++counts_.notRecording;continue;}
            if(!placed){++counts_.noPlace;continue;}
            if(!gate_.worth(d.address,d.signal,at.latitude,at.longitude)){++counts_.same;continue;}
            const int size=wigle::bleRow(text,sizeof text,d.address,d.name,d.signal,at,d.company);
            if(size>0 && write(text,static_cast<std::size_t>(size)))++counts_.bleRows;else ++counts_.notWritten;
        }
        if(devices.bad())++counts_.bad;
    }
    // A Bluetooth device the manager's own radio heard: a row as a node's would be, by the same rules, and
    // counted among the Bluetooth rows and on its own.
    template<class Write> void heard(const uint8_t address[6],const char* name,int8_t signal,uint16_t company,uint32_t nowMs,Write write) {
        namespace wigle=skateboard::core::wigle;
        if(!wanted(nowMs)){++counts_.notRecording;return;}
        wigle::Stamp at;
        if(!stamp(nowMs,at)){++counts_.noPlace;return;}
        if(!gate_.worth(address,signal,at.latitude,at.longitude)){++counts_.same;return;}
        char text[192];
        const int size=wigle::bleRow(text,sizeof text,address,name,signal,at,company);
        if(size>0 && write(text,static_cast<std::size_t>(size))){++counts_.bleRows;++counts_.ownRows;}else ++counts_.notWritten;
    }
    const Counts& counts() const {return counts_;}
    // Seconds since 1970 as a date and a time of day, UTC.
    static void civil(uint32_t utc,skateboard::core::wigle::Stamp& out) {
        const uint32_t days=utc/86400,rest=utc%86400;
        out.hour=static_cast<uint8_t>(rest/3600);out.minute=static_cast<uint8_t>(rest%3600/60);out.second=static_cast<uint8_t>(rest%60);
        // Days to a date, in whole numbers: the year reckoned from March so the leap day falls last.
        const uint32_t z=days+719468,era=z/146097,doe=z-era*146097,yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
        const uint32_t doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153;
        out.day=static_cast<uint8_t>(doy-(153*mp+2)/5+1);out.month=static_cast<uint8_t>(mp<10?mp+3:mp-9);
        out.year=static_cast<uint16_t>(yoe+era*400+(out.month<=2?1:0));
    }
private:
    static constexpr uint8_t fixed=skateboard::core::nodelink::HasFix|skateboard::core::nodelink::HasTime;
    static constexpr uint8_t moving=skateboard::core::nodelink::HasSpeed|skateboard::core::nodelink::HasCourse;
    skateboard::core::RecordGate gate_;
    skateboard::core::nodelink::PositionNow now_{},fix_{};
    uint8_t from_[3]{};bool have_=false,haveFix_=false;uint32_t at_=0,fixAt_=0;
    Counts counts_;
};
}
