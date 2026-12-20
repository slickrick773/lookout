#pragma once
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

// The route of a recording as a GPX 1.1 track: one file for each recording, one line for each
// point, written as the board moves. The closing line is written when the recording stops, so
// a file cut short by a power loss ends without it. closeCut() below closes such a file, and
// the firmware runs it on the track before the one it is starting.
namespace lookout::gpx {
constexpr char header[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<gpx version=\"1.1\" creator=\"lookout\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n"
    "<trk><name>lookout</name><trkseg>\n";
constexpr char footer[] = "</trkseg></trk></gpx>\n";

struct Point {
    double latitude=0,longitude=0;   // Decimal degrees.
    float altitudeM=0;               // Zero when the receiver gave none: left out.
    uint16_t year=0;uint8_t month=0,day=0,hour=0,minute=0,second=0;   // UTC.
    uint8_t satellites=0;            // Zero when not reported: left out.
    float hdop=0;                    // Zero when not reported: left out.
};

// One point as one line. The length written, or zero when it does not fit or is not a place on Earth.
inline std::size_t format(char* out,std::size_t room,const Point& p) {
    if(!(p.latitude>=-90 && p.latitude<=90 && p.longitude>=-180 && p.longitude<=180))return 0;
    std::size_t used=0;
    auto took=[&](int n) {used=n<0 || used+static_cast<std::size_t>(n)>=room?room:used+static_cast<std::size_t>(n);};
    auto left=[&]() {return room-used;};
    took(std::snprintf(out,room,"<trkpt lat=\"%.6f\" lon=\"%.6f\">",p.latitude,p.longitude));
    if(used<room && p.altitudeM!=0)took(std::snprintf(out+used,left(),"<ele>%.1f</ele>",static_cast<double>(p.altitudeM)));
    if(used<room)took(std::snprintf(out+used,left(),"<time>%04u-%02u-%02uT%02u:%02u:%02uZ</time>",unsigned(p.year),unsigned(p.month),unsigned(p.day),
                                    unsigned(p.hour),unsigned(p.minute),unsigned(p.second)));
    if(used<room && p.satellites)took(std::snprintf(out+used,left(),"<sat>%u</sat>",unsigned(p.satellites)));
    if(used<room && p.hdop>0)took(std::snprintf(out+used,left(),"<hdop>%.1f</hdop>",static_cast<double>(p.hdop)));
    if(used<room)took(std::snprintf(out+used,left(),"%s","</trkpt>\n"));
    return used<room?used:0;
}

// A track that power loss cut short: drop a last line that is not whole, then add the closing
// line, so the file reads as XML. Only a file that begins with this header is touched, and a
// whole one is left as it is. The numbers go to the serial port; docs/JOURNAL.md lists them.
enum class Cut : uint8_t {Absent=0,Whole=1,Closed=2,NotTrack=3,Failed=4};
// The tracks before the one being started, the newest first. Each that was cut is closed. The walk ends at the
// first that is whole, since the ones before that were seen to when it was started, or after `most`: one
// cut track used to be closed and no more, so two power losses in a row, or a close the card refused, left
// the earlier one open for good. `close(back)` closes the track `back` recordings ago and says what it found.
// Returns how many it closed.
//
// Ending at the first whole one takes it that every track before it was seen to. That is not so after a close
// the card refused: the next recording's track is whole, and the walk after that stopped there, so the refused
// one stayed open for good. So a walk is `thorough` (it does not end at a whole
// one, and goes back as far as `mostThorough`) the first time after every start, when nothing is remembered,
// and again after any walk in which a close failed. A cut track further back than `mostThorough` is not reached.
struct EarlierWalk {bool thorough=true;};
template <class Close> unsigned closeEarlier(unsigned before,unsigned most,unsigned mostThorough,EarlierWalk& memory,Close close) {
    unsigned closed=0;bool failed=false;
    const bool thorough=memory.thorough;
    const unsigned far=thorough?mostThorough:most;
    for(unsigned back=1;back<=before && back<=far;++back) {
        const Cut found=close(back);
        if(found==Cut::Closed)++closed;
        else if(found==Cut::Failed)failed=true;
        else if(found==Cut::Whole && !thorough)break;
    }
    memory.thorough=failed;
    return closed;
}
inline Cut closeCut(const char* path) {
    errno=0;
    const int fd=::open(path,O_RDWR);
    if(fd<0)return errno==ENOENT?Cut::Absent:Cut::Failed;
    auto done=[&](Cut result) {::close(fd);return result;};
    constexpr off_t opening=sizeof header-1,closing=sizeof footer-1;
    char text[256];                                // More than the longest point line.
    const off_t size=::lseek(fd,0,SEEK_END);
    if(size<0)return done(Cut::Failed);
    if(size<opening)return done(Cut::NotTrack);
    if(::lseek(fd,0,SEEK_SET)!=0 || ::read(fd,text,opening)!=opening)return done(Cut::Failed);
    if(std::memcmp(text,header,opening))return done(Cut::NotTrack);
    const off_t tail=size-opening<static_cast<off_t>(sizeof text)?size-opening:static_cast<off_t>(sizeof text);
    if(::lseek(fd,size-tail,SEEK_SET)<0 || ::read(fd,text,tail)!=tail)return done(Cut::Failed);
    if(tail>=closing && !std::memcmp(text+tail-closing,footer,closing))return done(Cut::Whole);
    off_t keep=tail;                               // Bytes of the tail up to and including its last line end.
    while(keep>0 && text[keep-1]!='\n')--keep;
    if(keep==0 && tail)return done(Cut::NotTrack); // No line end in sight: not one of these files.
    const off_t end=size-tail+keep;
    if(end<size && ::ftruncate(fd,end)!=0)return done(Cut::Failed);
    if(::lseek(fd,end,SEEK_SET)!=end || ::write(fd,footer,closing)!=closing || ::fsync(fd)!=0)return done(Cut::Failed);
    return done(Cut::Closed);
}

// Which positions become points: the first of a recording, then one each time the board has
// moved a set distance from the last point, and no more than one a second. Standing still
// adds nothing. A receiver's wander while still can pass for movement; that is not filtered.
class Gate {
public:
    struct Settings {double movedM=5;uint32_t atLeastMs=1000;};
    Gate() = default;
    explicit Gate(Settings settings) : settings_(settings) {}
    void clear() {any_=false;}
    bool worth(double latitude,double longitude,uint32_t nowMs) {
        if(any_ && (nowMs-atMs_<settings_.atLeastMs || metresApart(latitude_,longitude_,latitude,longitude)<settings_.movedM))return false;
        any_=true;latitude_=latitude;longitude_=longitude;atMs_=nowMs;
        return true;
    }
    // Near enough over tens of metres: a degree of latitude is 111.32 km, and one of longitude
    // that much times the cosine of the latitude.
    static double metresApart(double latA,double lonA,double latB,double lonB) {
        const double north=(latB-latA)*111320.0;
        const double east=(lonB-lonA)*111320.0*std::cos(latA*3.14159265358979323846/180.0);
        return std::sqrt(north*north+east*east);
    }
private:
    Settings settings_;bool any_=false;double latitude_=0,longitude_=0;uint32_t atMs_=0;
};
}
