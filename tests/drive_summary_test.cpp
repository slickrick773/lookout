// What a drive came to (src/drive_summary.h): made-up drives written by the recording's own
// formatters, read back in pieces of every awkward size, whole and cut short.
#include "drive_summary.h"
#include "own_watch.h"
#include "skateboard/core/wigle.h"
#include <cassert>
#include <set>
#include <string>
#include <vector>
using namespace lookout;
namespace wigle=skateboard::core::wigle;
int main() {
    static std::vector<uint32_t> room(drives::Distinct::slots);
    drives::Distinct things(room.data(),room.size());
    // Times: against the known, and what is not one.
    assert(drives::seconds("1970-01-01 00:00:00")==-1 && drives::seconds("2000-01-01 00:00:00")==946684800);
    assert(drives::seconds("2026-12-15T21:57:34Z")==1797371854 && drives::seconds("2024-02-29 23:59:59")==1709251199);
    for(const char* bad:{"2026-13-01 00:00:00","2026-12-15 24:00:00","2026-12-15 21-57-34","2026-12-15","",  "0000-00-00 00:00:00"})assert(drives::seconds(bad)==-1);
    // Different things told apart, the same one met again not, and the two radios kept apart.
    {
        std::set<uint32_t> seen;
        for(uint32_t i=0;i<30000;++i) {
            const uint8_t a[6]={0x02,0x00,0x5e,static_cast<uint8_t>(i>>16),static_cast<uint8_t>(i>>8),static_cast<uint8_t>(i)};
            assert(things.add(a,false));assert(!things.add(a,false));
        }
        assert(things.count()==30000 && !things.full());
        const uint8_t first[6]={0x02,0x00,0x5e,0,0,0};assert(things.add(first,true));
        // Full: no new one is taken, the count stays where it was, and it says so.
        std::vector<uint32_t> few(64);drives::Distinct small(few.data(),few.size());
        for(uint8_t i=0;i<100;++i){const uint8_t a[6]={2,0,0,0,1,i};small.add(a,false);}
        assert(small.count()==56 && small.full());small.clear();assert(!small.count() && !small.full());
        drives::Distinct none(nullptr,64);assert(!none.ready() && !none.add(first,false) && !none.count());
    }
    // A drive: 40 networks and 25 devices, each met three times, along a straight road of 60 points.
    char text[wigle::headerRoom];assert(wigle::header(text,sizeof text,"lookout","ws-c5-35","LOOKOUT"));
    std::string csv=text,gpx=gpx::header;
    wigle::Stamp at;at.year=2026;at.month=12;at.day=15;at.hour=23;at.minute=58;
    for(int pass=0;pass<3;++pass) {
        at.second=static_cast<uint8_t>(pass*20);at.latitude=10+pass*.001;at.longitude=20;
        for(uint8_t i=0;i<40;++i){const uint8_t a[6]={2,0,0x5e,0x10,0,i};char row[192];assert(wigle::wifiRow(row,sizeof row,a,"made, up \"name\"","[WPA2-PSK-CCMP][ESS]",i%11+1,-60,at));csv+=row;}
        for(uint8_t i=0;i<25;++i){const uint8_t a[6]={2,0,0x5e,0x10,0,i};char row[192];assert(i%5?wigle::bleRow(row,sizeof row,a,"",-70,at,0x004c):wigle::classicRow(row,sizeof row,a,"",-70,at,0x240418));csv+=row;}   // One in five by Bluetooth Classic.
    }
    for(int i=0;i<60;++i) {                                     // Ten metres a point, two seconds apart, over midnight.
        lookout::gpx::Point p;p.latitude=10+i*10/111320.0;p.longitude=20;p.altitudeM=5;p.year=2026;p.month=12;
        const int s=23*3600+58*60+30+i*2;p.day=static_cast<uint8_t>(15+s/86400);p.hour=static_cast<uint8_t>(s/3600%24);p.minute=static_cast<uint8_t>(s/60%60);p.second=static_cast<uint8_t>(s%60);
        char line[176];assert(lookout::gpx::format(line,sizeof line,p));gpx+=line;
    }
    const std::string whole=gpx+lookout::gpx::footer;
    static drives::Reader reader(things);
    auto feed=[&](const std::string& s,std::size_t piece,bool track) {
        for(std::size_t i=0;i<s.size();i+=piece){const auto n=std::min(piece,s.size()-i);if(track)reader.track(s.data()+i,n);else reader.sightings(s.data()+i,n);}
        reader.fileDone();
    };
    for(std::size_t piece:{std::size_t(1),std::size_t(7),std::size_t(255),std::size_t(4096),std::size_t(1000000)})for(bool trackFirst:{false,true}) {
        reader.clear();
        if(trackFirst)feed(whole,piece,true);
        feed(csv,piece,false);
        if(!trackFirst)feed(whole,piece,true);
        const auto s=reader.summary();
        assert(s.networks==40 && s.devices==25 && reader.rows()==195 && reader.points()==60 && !reader.strange());
        assert(!std::strcmp(s.started,"2026-12-15 23:58") && s.seconds==148 && s.metres>=589 && s.metres<=590);
        assert(!s.recorded && !s.atLeast);
    }
    // Where it went, and what the watch list tells at once: marked where it was loudest, once each.
    {
        using namespace skateboard::core;
        const WatchEntry makers[]={{{0x02,0x00,0x5e},"MADE UP CAM",24,watchAlert},{{0x02,0x00,0x5f},"MADE UP ROUTER",24,watchCorroborate}};
        const BleWatchEntry ble[]={{0x1234,"","MADE UP GLASS",watchAlert},{0x4321,"","MADE UP TAG",watchAlert,0,0xFFFF,10}};
        Watchlist list;list.entries=makers;list.count=2;list.ble=ble;list.bleCount=2;
        static drives::Route route;reader.route(&route,&list);
        std::string rows;char row[192];
        auto wifi=[&](std::initializer_list<uint8_t> a,const char* name,int rssi,double north) {
            uint8_t b[6];std::copy(a.begin(),a.end(),b);at.latitude=north;assert(wigle::wifiRow(row,sizeof row,b,name,"[ESS]",6,rssi,at));rows+=row;};
        auto blue=[&](std::initializer_list<uint8_t> a,const char* name,int rssi,uint16_t company) {
            uint8_t b[6];std::copy(a.begin(),a.end(),b);assert(wigle::bleRow(row,sizeof row,b,name,rssi,at,company));rows+=row;};
        at.hour=21;at.minute=57;
        wifi({2,0,0x5e,0,0,1},"",-80,10.001);at.minute=58;wifi({2,0,0x5e,0,0,1},"TEST CAM, A LONG NAME OF ITS OWN",-50,10.002);at.minute=59;wifi({2,0,0x5e,0,0,1},"",-70,10.003);
        wifi({2,0,0x5f,0,0,1},"ROUTER",-40,10.002);wifi({2,0,0x60,0,0,1},"NOBODY",-40,10.002);
        blue({2,0,0x61,0,0,1},"",-60,0x1234);blue({2,0,0x61,0,0,2},"",-60,0x4321);blue({2,0,0x61,0,0,3},"",-60,wigle::noMaker);
        for(std::size_t piece:{std::size_t(1),std::size_t(100),std::size_t(100000)}) {
            reader.clear();feed(whole,piece,true);feed(rows,piece,false);
            assert(!reader.strange() && reader.rows()==8 && route.markCount==2 && !route.more);
            const auto& cam=route.marks[0];
            assert(cam.watch==1 && !cam.bluetooth && cam.signal==-50 && cam.rows==3 && cam.north==10002000 && cam.east==20000000 && !std::strcmp(cam.first,"21:57"));
            assert(!std::strncmp(cam.name,"TEST CAM",8) && std::strlen(cam.name)==20);
            assert(route.marks[1].watch==3 && route.marks[1].bluetooth && route.marks[1].rows==1);
            assert(route.pointCount==60 && route.points[0].north==10000000 && route.last.north==route.points[59].north);
            for(std::size_t i=0;i<60;++i)assert(!route.points[i].gap);
        }
        // More than there is room for: the first ones stand, and it says there were more.
        rows.clear();for(uint8_t i=0;i<40;++i)wifi({2,0,0x5e,0,1,i},"",-60,10);
        reader.clear();feed(rows,5000,false);assert(route.markCount==drives::Route::mostMarks && route.more && !route.any);
        // Of those that are on the holder's own list alone the last make way for Lookout's own, and it says so. One of both lists is Lookout's.
        {
            static OwnWatch own;auto* to=own.spare();lookout::ownwatch::Parser parser(*to);const std::string text="address=02:00:60\naddress=02:00:5E:00:01:07\n";
            parser.take(text.data(),text.size());parser.end();own.use();
            Watchlist both=list;both.own=&own;reader.route(&route,&both);
            rows.clear();for(uint8_t i=0;i<40;++i)wifi({2,0,0x60,0,1,i},"UNIT",-60,10);
            for(uint8_t i=0;i<9;++i)wifi({2,0,0x5e,0,1,i},"",-60,10);
            reader.clear();feed(rows,5000,false);assert(route.markCount==drives::Route::mostMarks && route.more);
            for(uint8_t i=0;i<drives::Route::mostMarks;++i){const auto& m=route.marks[i];assert(m.address[2]==(i<23?0x60:0x5e) && m.address[5]==(i<23?i:i-23) && m.his==(i<23));}
            rows.clear();for(uint8_t i=0;i<40;++i)wifi({2,0,0x5e,0,1,i},"",-60,10);
            wifi({2,0,0x60,0,1,1},"UNIT",-60,10);reader.clear();feed(rows,5000,false);
            for(const auto& m:route.marks)assert(m.address[2]==0x5e);
            reader.route(&route,&list);
        }
        // A gap needs a point before it. The first point never starts a break.
        route.clear();route.point(0,0,true);route.point(0,0,true);
        assert(route.pointCount==2 && !route.points[0].gap && route.points[1].gap);
        // Hours of it: thinned evenly to the room, both ends kept, the one gap still there and only one.
        for(int count:{511,512,513,1025,20000})for(int gapAt:{0,1,300,count-1}) {
            route.clear();
            for(int i=0;i<count;++i)route.point(10+i*6/111320.0+(gapAt && i>=gapAt?.01:0),20,gapAt && i==gapAt);
            assert(route.pointCount>=(count<512?std::size_t(count):std::size_t(200)) && route.pointCount<=512 && route.points[0].north==10000000);
            assert(route.last.north==drives::Route::millionths(10+(count-1)*6/111320.0+(gapAt?.01:0)));
            std::size_t gaps=0;for(std::size_t i=0;i<route.pointCount;++i)gaps+=route.points[i].gap;
            assert(gaps+route.gapWaiting==std::size_t(gapAt!=0));
            for(std::size_t i=1;i<route.pointCount;++i)assert(route.points[i].north>route.points[i-1].north);
            if(!gapAt)assert(drives::Route::apart(route.points[route.pointCount-1],route.last)<=route.spacing);
        }
        // In the file: a stop is no gap, and a stretch with no point and far off after it is one.
        std::string broken=lookout::gpx::header;
        for(int i=0;i<30;++i) {
            lookout::gpx::Point p;p.latitude=10+i*10/111320.0+(i>=20?.005:0);p.longitude=20;p.year=2026;p.month=12;p.day=15;p.hour=1;
            const int sec=i*2+(i>=10?300:0)+(i>=20?30:0);p.minute=static_cast<uint8_t>(sec/60);p.second=static_cast<uint8_t>(sec%60);
            char line[176];assert(lookout::gpx::format(line,sizeof line,p));broken+=line;
        }
        reader.clear();feed(broken,333,true);assert(route.pointCount==30);
        for(std::size_t i=0;i<30;++i)assert(route.points[i].gap==(i==20));
        // A place that is none on Earth is passed over.
        reader.clear();feed("<trkpt lat=\"95.0\" lon=\"20.0\"><time>2026-12-15T21:57:34Z</time></trkpt>\n",50,true);assert(!route.any && reader.strange()==1);
        reader.route(nullptr,nullptr);
    }
    // Cut short: the half line is passed over and counted, the rest stands. One file alone will do.
    reader.clear();feed(csv.substr(0,csv.size()-30),100,false);
    assert(reader.rows()==194 && reader.strange()==1 && reader.summary().networks==40 && !reader.summary().metres && reader.summary().seconds==40);
    reader.clear();feed(gpx.substr(0,gpx.size()-12),100,true);
    assert(reader.points()==59 && reader.strange()==1 && !reader.summary().networks && reader.summary().seconds==116);
    // Not one of ours, or a line longer than any of ours: counted, and nothing made of it.
    reader.clear();feed(std::string(5000,'x')+"\n,,,,\n02:00:5e:10:00:zz,a,b,2026-12-15 21:57:34,1,2412,-60,1,1,1,1,,,WIFI\n",64,false);
    assert(!reader.rows() && reader.strange()==3 && !reader.summary().started[0]);
    reader.clear();assert(!reader.summary().seconds && !reader.summary().metres);
    // The file a recording leaves: there and back, and anything short or foreign refused.
    drives::Summary s;std::strcpy(s.started,"2026-12-15 21:57");s.seconds=316;s.metres=1380;s.networks=2218;s.devices=2805;s.alerts=2;s.cardErrors=13;s.cardRestarts=1;s.rowsLost=4;s.atLeast=true;
    char out[drives::Summary::formatRoom];const auto n=s.format(out,sizeof out);assert(n && !s.format(out+0,20));
    s.format(out,sizeof out);
    drives::Summary back;assert(back.parse(out,n) && back.recorded && back.atLeast && !std::strcmp(back.started,s.started));
    assert(back.seconds==316 && back.metres==1380 && back.networks==2218 && back.devices==2805 && back.alerts==2 && back.cardErrors==13 && back.cardRestarts==1 && back.rowsLost==4);
    for(std::size_t cut=0;cut<n;++cut){drives::Summary other;assert(!other.parse(out,cut) && !other.recorded);}
    {std::string later=std::string(out,n);later.insert(later.find("end,1"),"something_new,7\n");drives::Summary other;assert(other.parse(later.data(),later.size()));}
    {std::string wrong=std::string(out,n);wrong.replace(wrong.find("316"),3,"-31");drives::Summary other;assert(!other.parse(wrong.data(),wrong.size()));}
    {drives::Summary undated,other;char t[drives::Summary::formatRoom];const auto m=undated.format(t,sizeof t);assert(m && other.parse(t,m) && !other.started[0]);}
    {   // The largest numbers fit the room the firmware gives.
        drives::Summary big;std::strcpy(big.started,"2026-12-15 21:57");big.seconds=big.metres=big.networks=big.devices=big.alerts=big.cardErrors=big.cardRestarts=big.rowsLost=UINT32_MAX;big.atLeast=true;
        char t[drives::Summary::formatRoom];assert(big.format(t,sizeof t));
    }
    std::puts("drive summary: counted from the files in pieces of any size, whole or cut; its own file there and back");
}
