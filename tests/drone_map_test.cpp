// The drones near by on DRIVE's map (src/drone_map.h, src/manager_map.h): which are drawn, how old, and where. Made-up places,
// all within a degree of nought, and made-up addresses.
#include "drone_map.h"
#include "manager_way.h"
#include "skateboard/slick.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
using namespace lookout;using namespace lookout::manager;
namespace {
struct Blank {bool read(uint8_t,uint32_t,uint32_t,uint16_t* into) {for(std::size_t i=0;i<squares::pixels;++i)into[i]=0;return true;}};
struct Seen final : skateboard::Painter {
    skateboard::Rect room{};long outside=0;std::vector<std::string> words;std::vector<skateboard::Rect> boxes;uint16_t color=0;long colored=0;
    void fill(skateboard::Rect r,uint16_t c) override {if(r.w>0 && r.h>0){if(r.x<room.x || r.y<room.y || r.x+r.w>room.x+room.w || r.y+r.h>room.y+room.h)++outside;if(c==color)colored+=r.w*r.h;}}
    void text(skateboard::Rect r,const char* label,uint16_t,int=1) override {words.push_back(label);boxes.push_back(r);}
    int at(const std::string& what) const {for(std::size_t i=0;i<words.size();++i)if(words[i].rfind(what,0)==0)return static_cast<int>(i);return -1;}
};
void four(uint8_t* m,double v) {const auto n=static_cast<uint32_t>(static_cast<int32_t>(std::lround(v*1e7)));for(int i=0;i<4;++i)m[i]=static_cast<uint8_t>(n>>(8*i));}
struct Sky {
    std::unique_ptr<DroneFacts> facts=std::make_unique<DroneFacts>();
    void id(uint8_t who,const char* serial,uint32_t now) {uint8_t a[6]={2,0,0,0,0,who},m[25]{};m[1]=0x12;std::strncpy(reinterpret_cast<char*>(m+2),serial,20);facts->heard(a,m,25,now);}
    void is(uint8_t who,double n,double e,uint32_t now,DroneWho from={}) {uint8_t a[6]={2,0,0,0,0,who},m[25]{};m[0]=0x10;m[1]=0x20;four(m+5,n);four(m+9,e);facts->heard(a,m,25,now,from);}
    void pilot(uint8_t who,double n,double e,uint8_t stands,uint32_t now) {uint8_t a[6]={2,0,0,0,0,who},m[25]{};m[0]=0x40;m[1]=stands;four(m+2,n);four(m+6,e);facts->heard(a,m,25,now);}
};
}
int main() {
    using Flyer=MapTrail::Flyer;using Flown=MapTrail::Flown;
    {   // Fresh, then hollow, then gone; drawn again only for what shows.
        Sky sky;DroneMap map;
        assert(!map.step(nullptr,0) && !map.step(sky.facts.get(),1000) && !map.count());
        sky.is(1,0.5,0.5,2000);assert(map.step(sky.facts.get(),2000) && map.count()==1);
        const Flyer& f=map.flyers()[0];assert(f.placed && !f.piloted && !f.quiet);
        assert(!map.step(sky.facts.get(),2500) && !map.step(sky.facts.get(),9000));
        sky.pilot(1,0.49,0.5,1,9500);assert(!map.step(sky.facts.get(),9900));            // Once a second at most.
        assert(map.step(sky.facts.get(),10000) && f.piloted && f.stands==Flyer::Pilot && !f.quiet);
        assert(map.step(sky.facts.get(),17000) && f.quiet);                              // Its place is fifteen seconds old, whatever its pilot's is.
        sky.is(1,0.501,0.5,20000);assert(map.step(sky.facts.get(),20000) && !f.quiet);
        assert(map.step(sky.facts.get(),40000) && f.quiet && map.step(sky.facts.get(),80000) && !map.count());
        sky.is(1,0.5,0.5,90000);assert(map.step(sky.facts.get(),90000));
        assert(map.step(nullptr,90001) && !map.count() && !map.step(nullptr,90002));     // DRONE ID switched off.
        assert(map.step(sky.facts.get(),90003) && map.count()==1);                        // And on: at once.
    }
    {   // No place said is none drawn. A place heard a moment ahead of the clock is no age. One from a node is counted older.
        Sky sky;DroneMap map;sky.id(1,"MADEUP1",1000);sky.is(1,0,0,1000);sky.pilot(1,0,0,0,1000);assert(!map.step(sky.facts.get(),1000));
        sky.is(1,0.5,0.5,5300);assert(map.step(sky.facts.get(),5000) && !map.flyers()[0].quiet);
        Sky far;DroneMap of;far.is(1,0.5,0.5,1000,DroneWho(DroneFrom::Node));assert(of.step(far.facts.get(),12000) && !of.flyers()[0].quiet);
        assert(of.step(far.facts.get(),13100) && of.flyers()[0].quiet);
    }
    {   // One drone by Wi-Fi and by Bluetooth is one, with the newest of each of its places; two with no number are two.
        Sky sky;DroneMap map;sky.id(1,"MADEUP1",1000);sky.id(2,"MADEUP1",1000);
        sky.is(1,0.5,0.5,1000);sky.is(2,0.51,0.5,3000);sky.pilot(1,0.48,0.5,0,2500);
        assert(map.step(sky.facts.get(),3000) && map.count()==1);
        const auto at=squares::share(0.51,0.5),took=squares::share(0.48,0.5);const auto& f=map.flyers()[0];
        assert(f.at.x==at.x && f.at.y==at.y && f.pilot.y==took.y && f.stands==Flyer::TookOff);
        sky.is(3,0.5,0.5,3500);sky.is(4,0.5,0.5,3500);assert(map.step(sky.facts.get(),4000) && map.count()==3);
    }
    Blank blank;constexpr std::size_t kept=30;std::vector<uint16_t> memory(kept*squares::pixels);
    auto cache=std::make_unique<SquareCache<Blank>>(blank,memory.data(),kept,0x1FFFFu,"");auto& maps=*cache;
    auto route=std::make_unique<drives::Route>();route->clear();route->point(0.5,0.5,false);
    auto drawn=std::make_unique<MapTrail>();auto& map=*drawn;map.over(true);
    skateboard::Theme theme{};theme.warning=0xFD20;const skateboard::Rect room{0,44,390,230};const double one=squares::metresAPixel(0.5,16)/111195;   // A pixel, in degrees.
    const auto go=[&](std::initializer_list<Flyer> all) {std::vector<Flyer> v(all);map.drones(v.data(),v.size());assert(map.place(room,2,*route,&maps,MapTrail::View::Following) && map.flownCount()==v.size());};
    const auto drone=[&](double up,double right,bool quiet=false) {Flyer f;f.placed=true;f.quiet=quiet;f.at=squares::share(0.5+up*one,0.5+right*one);return f;};
    const auto with=[&](Flyer f,double up,double right,uint8_t stands) {f.piloted=true;f.stands=stands;f.pilot=squares::share(0.5+up*one,0.5+right*one);return f;};
    const auto paint=[&]() {Seen p;p.room=room;p.color=theme.warning;map.paint(p,theme);assert(!p.outside);for(const auto& b:p.boxes)assert(b.x>=room.x && b.x+b.w<=room.x+room.w && b.y>=room.y && b.y+b.h<=room.y+room.h);return p;};
    {   // In the room: where it is to the pixel, its pilot too, and the line from one to the other.
        go({with(drone(60,-80),-50,70,Flyer::Pilot)});const auto& f=map.flown(0);
        assert(f.drone==Flown::Here && std::abs(f.x-(195-80))<=1 && std::abs(f.y-(44+115-60))<=1 && f.pilot && f.line && f.lineX[0]==f.x && f.lineY[1]==f.pilotY);
        const auto p=paint();const int d=p.at("DRONE"),l=p.at("PILOT");assert(d>=0 && l>=0 && p.words[d]=="DRONE" && p.boxes[d].y<f.y && p.boxes[l].y>f.pilotY && p.colored>100);
        go({drone(60,-80,true)});const long hollow=paint().colored;go({drone(60,-80)});assert(hollow<paint().colored);
        go({with(drone(0,0),0,0,Flyer::TookOff)});assert(paint().at("TOOK OFF")>=0);
        go({with(drone(0,0),9,9,Flyer::Fixed)});assert(paint().at("FIXED AT")>=0);
    }
    {   // Beyond it: an arrow at the edge the way it is, and how far. Each way round, and right out at the map's other side.
        for(const auto& c:{std::array<int,3>{900,0,0},{0,900,8},{-900,0,16},{0,-900,24},{700,700,4}}) {
            go({with(drone(c[0],c[1]),-20,20,Flyer::Pilot)});const auto& f=map.flown(0);
            assert(f.drone==Flown::Beyond && std::abs(int(f.way)-c[2])<=1 && f.line && f.pilot);
            const auto p=paint();assert(p.words[p.at("DRONE")]==(c[2]==4?"DRONE 1.5 MI":"DRONE 1.3 MI"));
        }
        go({drone(300,0,true)});assert(paint().at("DRONE WAS 0.4 MI")>=0);
        Flyer away;away.placed=true;away.at=squares::share(-60,170);go({away});assert(map.flown(0).drone==Flown::Beyond && paint().at("DRONE FAR")>=0);
        Flyer alone;alone.piloted=true;alone.pilot=squares::share(0.5,0.5);alone.stands=Flyer::Pilot;go({alone});assert(!map.flown(0).drone && map.flown(0).pilot && !map.flown(0).line && paint().at("PILOT")>=0);
    }
    {   // The words of one beyond do not go over one that is in the room.
        go({drone(0,900),drone(18,150)});const auto p=paint();const auto& here=map.flown(1);int far=-1;
        for(std::size_t i=0;i<p.words.size();++i)if(p.words[i]!="DRONE" && !p.words[i].rfind("DRONE",0))far=static_cast<int>(i);
        assert(here.drone==Flown::Here && far>=0 && (p.boxes[far].y>here.y+9 || p.boxes[far].x>here.x+9 || p.boxes[far].x+p.boxes[far].w<here.x-9));
    }
    {   // Under what the page lays over the room it would not be seen: an arrow, in the part left clear.
        const skateboard::Rect part{104,80,234,180};map.clearParts(&part,1);
        go({drone(0,-150)});const auto& f=map.flown(0);assert(f.drone==Flown::Beyond && f.way==24 && f.x>=part.x && f.x<part.x+part.w);
        const auto p=paint();const auto b=p.boxes[p.at("DRONE")];assert(b.x>=part.x && b.x+b.w<=part.x+part.w);
        go({drone(0,-60)});assert(map.flown(0).drone==Flown::Here);
        map.clearParts(nullptr,0);
    }
    {   // A page of 800 by 480 says no part is clear, and has its tiles and buttons down both sides: in the middle half.
        const skateboard::Rect large{0,60,800,358};const Flyer all[]={drone(900,1200),drone(20,2000),drone(-900,-1500)};map.drones(all,3);
        assert(map.place(large,3,*route,&maps,MapTrail::View::Following));Seen p;p.room=large;map.paint(p,theme);int said=0;
        for(std::size_t i=0;i<3;++i)assert(map.flown(i).drone==Flown::Beyond && map.flown(i).x>=200 && map.flown(i).x<600);
        for(std::size_t i=0;i<p.words.size();++i)if(!p.words[i].rfind("DRONE",0)){++said;assert(p.boxes[i].x>=200 && p.boxes[i].x+p.boxes[i].w<=600 && p.boxes[i].y+p.boxes[i].h<=390);}
        assert(said==3);
    }
    {   // On DRIVE's own: the page gives the facts, a drone moves the drawing, and it goes with the switch.
        Sky sky;auto page=std::make_unique<Way>();auto& way=*page;way.from(route.get(),&maps);way.follow(true);way.room(room,2);
        uint32_t now=1000;way.moved(now);assert(!way.moved(now+=1000) || !way.moved(now+=1000));
        way.drones(sky.facts.get());assert(!way.moved(now+=1000));
        sky.is(1,0.5002,0.5,now);assert(way.moved(now+=1000) && way.map().flownCount()==1 && !way.moved(now+=1000));
        way.drones(nullptr);assert(way.moved(now+=1000) && !way.map().flownCount());
    }
    std::puts("drone map: all desk tests passed");
}
