#pragma once
#include "drive_route.h"
#include "gpx_track.h"
#include <algorithm>
#include <cctype>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// What a drive came to, for the saved drive's page in FILES: when, how long, how far, how many
// networks and Bluetooth devices, how many alerts, and whether the card gave trouble.
//
// A recording leaves it as a small file of its own beside the other two, Summary.csv, written
// once when both are closed. A drive from before that, or one cut by a power loss, has none: the
// same page is then made by reading its sightings and its track through (Reader below), which can
// tell everything but the alerts and the card's trouble. Those say they were not recorded.
//
// Counts, a time and a distance only: no name, no address and no place.
namespace lookout::drives {

// How many different things were met. Each is kept as a 32-bit number made from its address, so
// two in a ride of 25,000 might, about once in fourteen rides, be taken for one. Past seven
// eighths of the room no new one is taken and full() says the count is a floor.
class Distinct {
public:
    static constexpr std::size_t slots=65536;                  // 256 KB, in external memory on the board.
    Distinct(uint32_t* room,std::size_t count) : room_(room),slots_(room?count:0) {clear();}
    void clear() {if(slots_)std::memset(room_,0,slots_*sizeof *room_);count_=0;full_=false;}
    bool ready() const {return slots_!=0;}
    std::size_t count() const {return count_;}
    bool full() const {return full_;}
    // The number a thing is known by, never nought. What is kept of earlier drives goes by it too (met_before.h).
    static uint32_t key(const uint8_t address[6],bool bluetooth) {
        uint32_t h=2166136261u;                                // FNV-1a over the address and the radio.
        for(int i=0;i<6;++i)h=(h^address[i])*16777619u;
        h=(h^(bluetooth?1u:0u))*16777619u;
        h^=h>>15;h*=0x2c1b3c6du;h^=h>>12;                      // Spread it: the slot is taken from the low bits.
        return h?h:1;
    }
    // True when it had not been met before.
    bool add(const uint8_t address[6],bool bluetooth) {
        if(!slots_)return false;
        const uint32_t h=key(address,bluetooth);
        for(std::size_t i=h%slots_,n=0;n<slots_;i=i+1==slots_?0:i+1,++n) {
            if(room_[i]==h)return false;
            if(room_[i])continue;
            if(count_>=slots_/8*7){full_=true;return false;}
            room_[i]=h;++count_;return true;
        }
        full_=true;return false;
    }
private:
    uint32_t* room_;std::size_t slots_,count_=0;bool full_=false;
};

struct Summary {
    char started[17]{};                                        // "2026-12-15 21:57", UTC. Empty: not known.
    uint32_t seconds=0,metres=0,networks=0,devices=0;
    bool atLeast=false;                                        // More were met than could be told apart.
    bool recorded=false;                                       // Written by the recording itself: the rest is known.
    uint32_t alerts=0;                                         // Addresses told as an alert or a warning.
    uint32_t cardErrors=0,cardRestarts=0,rowsLost=0;           // Both files of the drive together.

    // The file. The first line names the layout; a reader takes the names it knows.
    std::size_t format(char* out,std::size_t room) const {
        const int n=std::snprintf(out,room,"lookout_summary,1\nstarted_utc,%s\nseconds,%" PRIu32 "\nmetres,%" PRIu32 "\nwifi_networks,%" PRIu32
                                  "\nbluetooth_devices,%" PRIu32 "\nat_least,%u\nalerts,%" PRIu32 "\ncard_errors,%" PRIu32 "\ncard_restarts,%" PRIu32 "\nrows_lost,%" PRIu32 "\nend,1\n",
                                  started,seconds,metres,networks,devices,unsigned(atLeast),alerts,cardErrors,cardRestarts,rowsLost);
        return n>0 && std::size_t(n)<room?std::size_t(n):0;
    }
    static constexpr std::size_t formatRoom=384;
    // False, and nothing changed, for anything but a whole file of this layout.
    bool parse(const char* text,std::size_t length) {
        Summary s;bool first=true,ended=false;unsigned seen=0;
        for(std::size_t at=0;at<length;) {
            const char* line=text+at;
            const auto* stop=static_cast<const char*>(std::memchr(line,'\n',length-at));
            if(!stop)return false;                             // Cut short.
            at+=static_cast<std::size_t>(stop-line)+1;
            const auto* comma=static_cast<const char*>(std::memchr(line,',',static_cast<std::size_t>(stop-line)));
            if(!comma)return false;
            const std::size_t name=static_cast<std::size_t>(comma-line),value=static_cast<std::size_t>(stop-comma-1);
            auto is=[&](const char* want) {return std::strlen(want)==name && !std::memcmp(line,want,name);};
            if(first){if(!is("lookout_summary") || value!=1 || comma[1]!='1')return false;first=false;continue;}
            if(is("started_utc")) {
                if(value && value!=sizeof s.started-1)return false;
                for(std::size_t i=0;i<value;++i)if(comma[1+i]<32 || comma[1+i]>126)return false;
                std::memcpy(s.started,comma+1,value);s.started[value]=0;continue;
            }
            uint32_t number=0;
            if(!value || value>10)return false;
            for(std::size_t i=0;i<value;++i) {
                const char c=comma[1+i];
                if(c<'0' || c>'9')return false;
                number=number*10+static_cast<uint32_t>(c-'0');
            }
            if(is("seconds")){s.seconds=number;++seen;}
            else if(is("metres")){s.metres=number;++seen;}
            else if(is("wifi_networks")){s.networks=number;++seen;}
            else if(is("bluetooth_devices")){s.devices=number;++seen;}
            else if(is("at_least"))s.atLeast=number!=0;
            else if(is("alerts")){s.alerts=number;++seen;}
            else if(is("card_errors")){s.cardErrors=number;++seen;}
            else if(is("card_restarts")){s.cardRestarts=number;++seen;}
            else if(is("rows_lost")){s.rowsLost=number;++seen;}
            else if(is("end"))ended=true;
        }
        if(first || !ended || seen!=8)return false;
        s.recorded=true;*this=s;return true;
    }
};

// Seconds since 1970 of "YYYY-MM-DD?HH:MM:SS", or -1.
inline int64_t seconds(const char* t) {
    static constexpr char shape[]="dddd-dd-dd dd:dd:dd";
    for(int i=0;i<19;++i) {
        if(shape[i]=='d'?!std::isdigit(static_cast<unsigned char>(t[i])):shape[i]==' '?t[i]!=' ' && t[i]!='T':t[i]!=shape[i])return -1;
    }
    auto two=[&](int i) {return (t[i]-'0')*10+t[i+1]-'0';};
    int y=two(0)*100+two(2);const int m=two(5),d=two(8);
    if(y<2000 || m<1 || m>12 || d<1 || d>31 || two(11)>23 || two(14)>59 || two(17)>60)return -1;
    y-=m<=2;                                                   // Days from the civil date, March first.
    const int era=y/400,yoe=y-era*400,doy=(153*(m+(m>2?-3:9))+2)/5+d-1,doe=yoe*365+yoe/4-yoe/100+doy;
    return (static_cast<int64_t>(era)*146097+doe-719468)*86400+two(11)*3600+two(14)*60+two(17);
}

// Reads a drive's two files in pieces, in any order, a line at a time. A line that is not whole,
// as the last of a file cut short is, or is not one of the recording's, is passed over and counted.
class Reader {
public:
    explicit Reader(Distinct& things) : things_(things) {}
    // Where it went and what on the alert list was heard, gathered as well when a route is given.
    void route(Route* to,const skateboard::core::Watchlist* list) {route_=to;list_=list;}
    const Route* route() const {return route_;}
    void clear() {if(route_)route_->clear();pointAt_=0;things_.clear();used_=0;skip_=false;networks_=devices_=rows_=points_=strange_=0;first_=last_=-1;started_[0]=0;metres_=0;}
    void sightings(const char* data,std::size_t length) {lines(data,length,[this] {sighting();});}
    void track(const char* data,std::size_t length) {lines(data,length,[this] {point();});}
    // Between the two files: what is left of a line belongs to neither.
    void fileDone() {if(used_ || skip_)++strange_;used_=0;skip_=false;}
    Summary summary() const {
        Summary s;
        std::memcpy(s.started,started_,sizeof s.started);
        s.seconds=first_>=0?static_cast<uint32_t>(last_-first_):0;s.metres=static_cast<uint32_t>(metres_);
        s.networks=networks_;s.devices=devices_;s.atLeast=things_.full();
        return s;
    }
    uint32_t rows() const {return rows_;}
    uint32_t points() const {return points_;}
    uint32_t strange() const {return strange_;}                // The sightings' two opening lines and the track's four are not.
private:
    template<class Each> void lines(const char* data,std::size_t length,Each each) {
        for(std::size_t i=0;i<length;++i) {
            if(data[i]=='\n') {
                if(skip_)++strange_;
                else {line_[used_]=0;each();}
                used_=0;skip_=false;
            } else if(used_+1<sizeof line_)line_[used_++]=data[i];
            else skip_=true;
        }
    }
    void time(const char* t) {
        const int64_t at=seconds(t);
        if(at<0)return;
        if(first_<0 || at<first_){first_=at;std::memcpy(started_,t,16);started_[10]=' ';started_[16]=0;}
        if(at>last_)last_=at;
    }
    static int hex(char c) {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;}
    void sighting() {
        if(!std::strncmp(line_,"WigleWifi-",10) || !std::strncmp(line_,"MAC,",4))return;
        const char* fields[14];std::size_t n=1;fields[0]=line_;
        for(const char* p=line_;*p;++p)if(*p==','){if(n==14){++strange_;return;}fields[n++]=p+1;}
        uint8_t address[6];bool good=n==14 && fields[1]-fields[0]==18 && fields[4]-fields[3]==20 && seconds(fields[3])>=0;
        for(int i=0;good && i<6;++i) {
            const int high=hex(line_[i*3]),low=hex(line_[i*3+1]);
            good=high>=0 && low>=0 && (i==5 || line_[i*3+2]==':');
            address[i]=static_cast<uint8_t>(high*16+low);
        }
        const bool bluetooth=good && (!std::strcmp(fields[13],"BLE") || !std::strcmp(fields[13],"BT"));
        if(!good || (!bluetooth && std::strcmp(fields[13],"WIFI"))){++strange_;return;}
        ++rows_;time(fields[3]);
        if(things_.add(address,bluetooth))++(bluetooth?devices_:networks_);
        if(!route_ || !list_)return;
        for(std::size_t i=1;i<n;++i)line_[fields[i]-line_-1]=0;   // Each field a word of its own.
        const Heard h{address,bluetooth,fields[1],fields[12][0]?static_cast<uint16_t>(std::strtoul(fields[12],nullptr,10)):skateboard::core::noCompany};
        const uint16_t which=toldBy(*list_,h);
        if(!which)return;
        const double north=std::strtod(fields[7],nullptr),east=std::strtod(fields[8],nullptr);
        if(place(north,east))route_->heard(h,which,north,east,std::max(-128,std::min(127,std::atoi(fields[6]))),fields[3]+11,hisAlone(*list_,h,which));
    }
    void point() {
        if(std::strncmp(line_,"<trkpt ",7)) {
            if(std::strncmp(line_,"<?xml",5) && std::strncmp(line_,"<gpx",4) && std::strncmp(line_,"<trk>",5) && std::strncmp(line_,"</trkseg>",9))++strange_;
            return;
        }
        const char* lat=std::strstr(line_,"lat=\"");const char* lon=std::strstr(line_,"lon=\"");const char* when=std::strstr(line_,"<time>");
        if(!lat || !lon || !when || std::strlen(when)<26 || seconds(when+6)<0 || !std::strstr(line_,"</trkpt>")){++strange_;return;}
        const double north=std::strtod(lat+5,nullptr),east=std::strtod(lon+5,nullptr);
        if(!place(north,east)){++strange_;return;}
        const double step=points_?gpx::Gate::metresApart(north_,east_,north,east):0;
        const int64_t at=seconds(when+6);
        // A point comes every few metres on the move. Long without one, and far off when it came: the way between is not known.
        if(route_)route_->point(north,east,points_ && step>150 && at-pointAt_>10);
        pointAt_=at;metres_+=step;
        north_=north;east_=east;++points_;time(when+6);
    }
    static bool place(double north,double east) {return north>=-90 && north<=90 && east>=-180 && east<=180;}
    Distinct& things_;Route* route_=nullptr;const skateboard::core::Watchlist* list_=nullptr;int64_t pointAt_=0;
    char line_[256];std::size_t used_=0;bool skip_=false;      // More than the longest row (192) or point (176).
    uint32_t networks_=0,devices_=0,rows_=0,points_=0,strange_=0;
    int64_t first_=-1,last_=-1;char started_[17]{};double metres_=0,north_=0,east_=0;
};
}
