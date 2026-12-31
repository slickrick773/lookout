// Passing a mapped plate reader, or a police or city camera (src/reader_ahead.h), and the bar over the pages (src/mapped_bar.h): when it is
// told, once, that a reader goes before a city camera, and anything heard before both. Made-up places near 0.5, 0.5, and locally administered addresses.
#include "ble_watchlist.h"
#include "device_tracker.h"
#include "lookout_app.h"
#include "manager_ahead.h"
#include "manager_cameras.h"
#include "map_cameras.h"
#include "network_tracker.h"
#include "reader_ahead.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>
namespace recon=lookout::recon;namespace squares=lookout::manager::squares;
using R=lookout::ReaderAhead;using K=lookout::LookoutApp;using lookout::manager::MappedCamera;
namespace {
constexpr uint32_t minute=60000,hour=60*minute;constexpr double metre=360/40075016.7,mph=0.44704;
// Places are metres east and north of a point of nowhere.
struct List final : lookout::manager::MappedCameras {
    std::vector<MappedCamera> all;bool there=true,room=true,others_=true,cities=true;unsigned asked=0,alone=0;
    void add(double east,double north,uint8_t kind=MappedCamera::PlateReader) {MappedCamera c;c.at=squares::share(0.5+north*metre,0.5+east*metre);c.kind=kind;all.push_back(c);}
    const MappedCamera* under(squares::Share a,squares::Share b,std::size_t& count) override {
        ++asked;const bool one=a.x==b.x && a.y==b.y;alone+=one;crowded_=!room && !one;assert(others_==cities);
        // Eight hundred metres each way, but for its own square alone.
        if(!one)assert(std::abs((b.x-a.x)*(40075016.7/4294967296.0)-1600)<2 && std::abs((b.y-a.y)*(40075016.7/4294967296.0)-1600)<2);
        count=all.size();return all.data();
    }
    const char* date() const override {return "2026-12-20";}
    bool any() const override {return there;}
    bool whole() const override {return false;}            // Late, refused or spoiled: no reason to ask for less.
    bool crowded() const override {return crowded_;}
    void others(bool on) override {others_=on;}
    void kinds(bool readers,bool spots) override {assert(readers || others_);assert(!spots);}
    bool due(uint32_t) override {return false;}
    bool crowded_=false;
};
struct Car {
    List list;std::unique_ptr<R::Told[]> memory=std::make_unique<R::Told[]>(R::most);R rule{*reinterpret_cast<R::Told(*)[R::most]>(memory.get())};
    uint32_t now=5000;double east=0,north=0,mps=0,degrees=0;bool said=true;uint32_t age=0;R::Wanted wanted{true,true};
    struct Heard {R::Telling what;double east,north;uint32_t at;bool tone,city;};std::vector<Heard> told;
    explicit Car(uint32_t from=5000):now(from) {}
    void second() {
        now+=1000;east+=mps*std::sin(degrees*squares::pi/180);north+=mps*std::cos(degrees*squares::pi/180);
        // The GPS says where it was `age` ago.
        const double back=mps*age/1000;R::Fix f;f.good=true;f.ageMs=age;f.north=0.5+(north-back*std::cos(degrees*squares::pi/180))*metre;f.east=0.5+(east-back*std::sin(degrees*squares::pi/180))*metre;
        f.speedSaid=f.courseSaid=said;f.mps=mps;f.degrees=degrees;
        list.cities=wanted.cities;const auto t=rule.step(now,f,list,wanted);if(t)told.push_back({t,east,north,now,rule.toneDue(),rule.city()});
        assert(!rule.step(now+400,f,list,wanted));                // Once a second, however often it is asked.
    }
    void go(double fast,double way,double metres) {mps=fast;degrees=way;for(double d=0;d<metres;d+=fast)second();}
    void wait(uint32_t ms) {mps=0;for(uint32_t t=0;t<ms;t+=1000)second();}
};
void rule() {
    // At a walk, 25, 45 and 70 mph, with a fix up to three seconds old: told once, some ten seconds before it, 50 m at the least and 400 m at the most.
    for(const double fast:{1.4,25*mph,45*mph,70*mph,110*mph})for(const uint32_t age:{0u,900u,2900u})for(const double way:{0.0,90.0,217.0}) {
        Car c;c.age=age;const double s=std::sin(way*squares::pi/180),k=std::cos(way*squares::pi/180);const bool city=age==900;c.list.add(1500*s+8*k,1500*k-8*s,city?MappedCamera::Police:MappedCamera::PlateReader);c.go(fast,way,2500);
        assert(c.told.size()==1 && c.told[0].what==R::Ahead && c.told[0].tone && c.told[0].city==city && c.rule.cities()==city);
        const double left=1500-(c.told[0].east*s+c.told[0].north*k),want=std::min(400.0,std::max(50.0,fast*10));
        assert(left<=want+1 && left>=want-fast-1);
    }
    {   // On the next street over, a block away: not a word, either side, at any speed. Across a wide street: told.
        for(const double fast:{1.4,25*mph,70*mph})for(const double side:{-100.0,100.0}){Car c;c.list.add(side,1500);c.go(fast,0,2500);assert(c.told.empty());}
        for(const double side:{-28.0,28.0}){Car c;c.list.add(side,1500);c.go(25*mph,0,2500);assert(c.told.size()==1);}
        Car c;c.list.add(50,1500);c.go(70*mph,0,2500);assert(c.told.size()==1);            // 300 m off the way may bend: 30 m and 8 % of it to the side.
    }
    {   // Round a corner: nothing while the way goes past the street it is on, and told once the board has turned into it.
        Car c;c.list.add(150,1000);c.go(11,0,1000);assert(c.told.empty());c.go(11,90,300);assert(c.told.size()==1 && c.told[0].what==R::Ahead && c.told[0].east<60);
        // One 25 m round the corner is here before the turn.
        Car d;d.list.add(25,1000);d.list.add(25,-900);d.go(11,0,1010);assert(d.told.size()==1);
    }
    {   // HERE: beside the board, when it begins to go or the fix comes; one behind it further than that is not told.
        Car c;c.list.add(-12,-10);c.go(11,0,5);assert(c.told.size()==1 && c.told[0].what==R::Here);
        Car d;d.list.add(0,-45);d.go(11,0,300);assert(d.told.empty());
    }
    {   // Parked, or with a speed or a course the GPS does not say, a fix too old, no fix, no list, another kind: nothing.
        Car c;c.list.add(10,10);c.wait(minute);assert(c.told.empty());c.said=false;c.go(11,0,50);assert(c.told.empty());c.said=true;c.north=0;c.age=3000;c.go(11,0,50);assert(c.told.empty());
        c.age=0;c.north=0;c.list.there=false;c.go(11,0,50);assert(c.told.empty());
        c.list.there=true;c.list.all[0].kind=MappedCamera::Unconfirmed;c.north=0;c.go(11,0,50);assert(c.told.empty());
        R::Fix none;assert(!c.rule.step(c.now+5000,none,c.list,c.wanted));
        c.list.all[0].kind=MappedCamera::PlateReader;c.north=0;c.go(11,0,50);assert(c.told.size()==1);
    }
    {   // The way back is quiet, and any way past for four hours after the board was last near; then it is told again. A clock that goes round is no matter.
        for(const uint32_t from:{5000u,UINT32_MAX-90*minute}) {
            Car c(from);c.list.add(5,1000);c.go(11,0,2000);assert(c.told.size()==1);c.go(11,180,2000);assert(c.told.size()==1);
            const uint32_t last=c.now;c.wait(3*hour);c.go(11,0,2000);assert(c.told.size()==1 && c.rule.quiet()==1);   // Near again: the four hours are from here.
            c.wait(3*hour+30*minute);assert(uint32_t(c.now-last)>6*hour);c.go(11,180,2000);assert(c.told.size()==1);
            c.wait(4*hour);assert(!c.rule.quiet());c.go(11,0,2000);assert(c.told.size()==2);
        }
        // Parked all day beside one: not told as the board drives off.
        Car p;p.list.add(5,300);p.go(11,0,290);assert(p.told.size()==1);p.wait(9*hour);p.go(11,0,500);assert(p.told.size()==1);
    }
    {   // Four poles of one crossing are one telling; two of them 150 m apart are two. The nearest first.
        Car c;c.list.add(12,1012);c.list.add(-12,988);c.list.add(12,988);c.list.add(-12,1040);c.go(11,0,2000);assert(c.told.size()==1);
        Car d;d.list.add(5,1150);d.list.add(5,1000);d.go(30,0,2000);assert(d.told.size()==2 && d.told[0].north<=1000-250 && d.told[1].at>d.told[0].at);
    }
    {   // A tone at most once a minute from the last tone; the others are told without one.
        Car c;for(int i=1;i<=12;++i)c.list.add(5,i*200);c.go(10,0,2500);assert(c.told.size()==12);
        uint32_t last=0;unsigned tones=0;for(const auto& t:c.told){assert(t.tone==(!tones || t.at-last>=minute));if(t.tone){last=t.at;++tones;}}
        assert((tones==3 || tones==4) && c.rule.tellings()==12);
    }
    {   // No room for all round it: its own square's alone is asked for, until the board is in another; and it is told all the same.
        Car c;c.list.room=false;c.list.add(5,1000);const auto square=[&] {return squares::share(0.5+c.north*metre,0.5).y>>(32-R::askZoom);};
        const auto from=square();c.go(11,0,1500);assert(c.told.size()==1 && c.rule.narrow() && c.list.asked==c.list.alone+1+from-square());
        c.go(70,0,9000);assert(c.rule.narrow() && from-square()>=4 && c.list.asked==c.list.alone+1+from-square());
        c.list.room=true;c.go(70,0,9000);assert(!c.rule.narrow());
    }
    {   // More told places than there is room for: the one longest gone makes way, and is told again; the others stay quiet.
        Car c;for(int i=0;i<530;++i)c.list.add(5,500+i*150);c.go(30,0,80500);assert(c.told.size()==530 && c.rule.quiet()==R::most);
        c.go(30,180,500);assert(c.told.size()==530);
        c.north=0;c.go(30,0,1200);assert(c.told.size()>530);
    }
}
constexpr uint8_t police=MappedCamera::Police;
void cities() {
    // On one pole, or a step from it either way: the reader's alone, at every speed, whichever of them comes first.
    for(const double fast:{1.4,5.0,11.0,70*mph,110*mph})for(const double apart:{-28.0,-10.0,0.0,10.0,28.0}) {
        Car c;c.list.add(5,1000+apart,police);c.list.add(5,1000);c.go(fast,0,2000);
        assert(c.told.size()==1 && !c.told[0].city && c.told[0].what==R::Ahead && c.told[0].tone && !c.rule.cities());
    }
    {   // One within 100 m past a reader told is quiet; further on it is told, once the reader's bar has had its time.
        Car c;c.list.add(5,1000);c.list.add(5,1097,police);c.go(11,0,2000);assert(c.told.size()==1 && !c.told[0].city);
        Car d;d.list.add(5,1000);d.list.add(5,1105,police);d.go(70*mph,0,2000);
        assert(d.told.size()==2 && !d.told[0].city && d.told[1].city && d.told[1].at-d.told[0].at==4000 && d.told[1].north<1105 && !d.told[1].tone);
        static_assert(R::readerAloneMs>=lookout::MappedBar::showsMs);
    }
    {   // A reader on the next street over, never told, keeps no city camera quiet; nor does one whose switch is off, on the same pole.
        Car c;c.list.add(5,1000,police);c.list.add(-90,1000);c.go(11,0,2000);assert(c.told.size()==1 && c.told[0].city);
        Car d;d.wanted.readers=false;d.list.add(5,1000);d.list.add(5,1000,police);d.go(11,0,2000);assert(d.told.size()==1 && d.told[0].city);
        // And it has its word though the board turns off before the reader.
        Car e;e.list.add(5,1000,police);e.list.add(5,1025);e.go(5,0,960);assert(e.told.empty());e.list.all.pop_back();e.go(5,0,20);assert(e.told.size()==1 && e.told[0].city);
    }
    {   // A city camera told a moment before keeps no reader quiet, 60 m on or right beside it, nor its notes.
        Car c;c.list.add(5,1000,police);c.list.add(5,1060);c.go(11,0,2000);
        assert(c.told.size()==2 && c.told[0].city && c.told[0].tone && !c.told[1].city && c.told[1].tone && c.told[1].at-c.told[0].at<10000);
        // The way back is quiet for both.
        c.go(11,180,2000);assert(c.told.size()==2);
    }
    {   // Further from a reader than a pole's own, it has its word first. A reader on the way that is quiet itself, one off the way, and a spot
        // not confirmed on the same pole keep it from nothing.
        Car c;c.list.add(5,968,police);c.list.add(5,1000);c.go(11,0,2000);assert(c.told.size()==2 && c.told[0].city && !c.told[1].city);
        Car d;d.list.add(5,1000,police);d.list.add(5,1000,MappedCamera::Unconfirmed);d.go(11,0,2000);assert(d.told.size()==1 && d.told[0].city);
        Car e;e.list.add(20,1000,police);e.list.add(45,1000);e.go(11,0,2000);assert(e.told.size()==1 && e.told[0].city);
        Car f;f.list.add(5,1000);f.list.add(5,1090);f.list.add(5,1115,police);f.go(11,0,2000);assert(f.told.size()==2 && f.told[1].city && f.told[1].what==R::Ahead);
    }
    {   // Four of one crossing are one telling, one beside the board is HERE, and one waits for no other of its kind.
        Car c;c.list.add(12,1012,police);c.list.add(-12,988,police);c.list.add(12,988,police);c.list.add(-12,1040,police);c.go(11,0,2000);assert(c.told.size()==1);
        Car d;d.list.add(-12,-10,police);d.go(11,0,5);assert(d.told.size()==1 && d.told[0].city && d.told[0].what==R::Here);
        Car e;e.list.add(5,1000,police);e.list.add(5,1105,police);e.go(110*mph,0,2000);assert(e.told.size()==2 && e.told[1].at-e.told[0].at<R::readerAloneMs);
    }
    {   // Each switch by itself, and neither: with none on nothing is told and the list is not asked.
        for(const bool readers:{false,true})for(const bool on:{false,true}) {
            Car c;c.wanted={readers,on};c.list.add(5,1000);c.list.add(5,1500,police);c.go(11,0,2000);
            assert(c.told.size()==static_cast<std::size_t>(readers)+on && c.rule.cities()==on && (c.list.asked>0)==(readers || on));
        }
        // Switched on beside one, it is told there and then.
        Car c;c.wanted.cities=false;c.list.add(5,1000,police);c.go(11,0,950);assert(c.told.empty());c.wanted.cities=true;c.go(11,0,11);assert(c.told.size()==1);
    }
    // Any mixture of the two, any way through it: every reader is told at the second and with the notes it would have had with no city
    // camera there; a city camera's note is never within a minute of any sound before it; and none is told under a reader's bar.
    std::mt19937 dice(41);unsigned readers=0,others=0,rightAfter=0;
    for(int run=0;run<300;++run) {
        Car both,alone;alone.wanted.cities=false;
        for(int i=0;i<60;++i) {
            const double east=dice()%700-350.0,north=dice()%4000;const bool city=i%2;
            both.list.add(east,north,city?police:MappedCamera::PlateReader);if(!city)alone.list.add(east,north);
            if(city && !(dice()%3))both.list.add(east+dice()%30,north);if(city && both.list.all.back().kind!=police){alone.list.all.push_back(both.list.all.back());}
        }
        for(int leg=0;leg<4;++leg){const double fast=5+dice()%28,way=dice()%2?0:180+dice()%40-20.0,far=800+dice()%1500;both.go(fast,way,far);alone.go(fast,way,far);}
        std::vector<Car::Heard> of;uint32_t reader=0,any=0,told=0;
        for(const auto& t:both.told) {
            assert(t.tone==(t.city?!any || t.at-any>=minute:!reader || t.at-reader>=minute));
            assert(!t.city || !told || t.at-told>=R::readerAloneMs);
            if(!t.city){rightAfter+=t.tone && any && t.at-any<minute;told=t.at;of.push_back(t);}
            if(t.tone){any=t.at;if(!t.city)reader=t.at;}
        }
        assert(of.size()==alone.told.size());
        for(std::size_t i=0;i<of.size();++i)assert(of[i].at==alone.told[i].at && of[i].what==alone.told[i].what && of[i].tone==alone.told[i].tone);
        readers+=static_cast<unsigned>(of.size());others+=both.rule.cities();
    }
    std::printf("  both kinds: %u readers told as if no city camera were there, %u of them sounding right after one; %u city cameras\n",readers,rightAfter,others);
    assert(readers>600 && others>300 && rightAfter>50);
}

// The list on a card, and the card's task between it and the rule, as on the board. Places are metres east and north of where four of the
// list's own squares meet.
struct Card {
    std::vector<uint8_t> file;bool refuse=false;unsigned begins=0;uint64_t bad=UINT64_MAX;   // `bad`: from here on it cannot be read.
    bool begin() {++begins;return !refuse;}
    void end() {}
    bool read(uint64_t at,void* into,std::size_t bytes) {assert(at+bytes<=file.size());if(at>=bad)return false;std::memcpy(into,file.data()+at,bytes);return true;}
};
struct NoGuard {void enter() {} void leave() {}};
struct Meeting {
    double north,east;
    Meeting() {
        const auto s=squares::share(0.5,0.5);const uint32_t x=((s.x>>20)+1)<<20,y=(s.y>>20)<<20;
        east=x/4294967296.0*360-180;north=std::atan(std::sinh(squares::pi*(1-2*(y/4294967296.0))))*180/squares::pi;
    }
    squares::Share at(double e,double n) const {return squares::share(north+n*metre,east+e*metre);}
} const meeting;
struct Town {                                              // Plate readers and the other kinds, as the file has them and as they are.
    List all;Card card;lookout::manager::cameras::Header head;
    void add(double east,double north,uint8_t kind=MappedCamera::PlateReader) {MappedCamera c;c.at=meeting.at(east,north);c.kind=kind;all.all.push_back(c);}
    void write() {
        std::vector<MappedCamera> places,second;for(const auto& c:all.all)(c.kind==MappedCamera::PlateReader?places:second).push_back(c);const auto key=[](const MappedCamera& c) {return (c.at.y>>20)<<12|c.at.x>>20;};
        const auto unconfirmed=std::count_if(second.begin(),second.end(),[](const MappedCamera& c) {return c.kind==MappedCamera::Unconfirmed;});
        using Cells=std::map<uint32_t,std::pair<uint32_t,uint32_t>>;Cells cells[2];
        for(auto* part:{&places,&second}) {
            std::sort(part->begin(),part->end(),[&](const MappedCamera& a,const MappedCamera& b) {return key(a)!=key(b)?key(a)<key(b):a.at.y!=b.at.y?a.at.y<b.at.y:a.at.x<b.at.x;});
            auto& of=cells[part==&second];for(uint32_t i=0;i<part->size();++i)++of.try_emplace(key((*part)[i]),i,0).first->second.second;
        }
        std::string text="lookout-cameras=1\nsource-date=2026-12-20\narea=MADE-UP COUNTY\ncredit=(C) MADE-UP CONTRIBUTORS\ncells="+std::to_string(cells[0].size())+"\ncameras="+std::to_string(places.size())+"\n";
        if(!second.empty())text+="other-cells="+std::to_string(cells[1].size())+"\npolice="+std::to_string(second.size()-static_cast<std::size_t>(unconfirmed))+"\nunconfirmed="+std::to_string(unconfirmed)+"\n";
        text.resize(512,'\n');auto& f=card.file;f.assign(text.begin(),text.end());
        const auto put=[&](uint32_t n) {for(int i=0;i<4;++i)f.push_back(static_cast<uint8_t>(n>>8*i));};
        for(const auto* part:{&places,&second}) {
            if(part->empty() && part==&second)break;
            f.resize((f.size()+511)/512*512);
            for(const auto& c:cells[part==&second]){put(c.first);put(c.second.first);put(c.second.second);}
            f.resize((f.size()+511)/512*512);
            for(const auto& c:*part){put(c.at.x);put(c.at.y);for(const int b:{int(c.kind),0,255,255,255,255,255,0})f.push_back(static_cast<uint8_t>(b));}
        }
        assert(lookout::manager::cameras::parse(text.data(),512,f.size(),head)==lookout::manager::cameras::Read::Good);
    }
};
struct Drive {                                             // One board on it, a straight way, a second at a time.
    static constexpr std::size_t room=512;                 // As the firmware has it (map_run.h).
    std::vector<MappedCamera> memory=std::vector<MappedCamera>(2*room);std::vector<uint8_t> block=std::vector<uint8_t>(512);
    std::unique_ptr<R::Told[]> told=std::make_unique<R::Told[]>(R::most);R rule{*reinterpret_cast<R::Told(*)[R::most]>(told.get())};
    Town& town;lookout::manager::CameraRelay<NoGuard,Card> relay{town.card,memory.data(),room,block.data(),R::askZoom};
    uint32_t now=5000;double east,north,mps,degrees;
    Drive(Town& t,double e,double n,double fast,double way):town(t),east(e),north(n),mps(fast),degrees(way) {relay.card(town.head);}
    R::Fix fix() const {R::Fix f;f.good=f.speedSaid=f.courseSaid=true;f.north=meeting.north+north*metre;f.east=meeting.east+east*metre;f.mps=mps;f.degrees=degrees;return f;}
    R::Wanted wanted{true,true};
    R::Telling second(bool busy=false) {
        now+=1000;east+=mps*std::sin(degrees*squares::pi/180);north+=mps*std::cos(degrees*squares::pi/180);
        const auto t=rule.step(now,fix(),relay,wanted);
        if(!busy)for(unsigned i=0;i<5;++i)relay.serve(now+i*100);
        return t;
    }
};
void fromCard() {
    // A card that holds back for three seconds, or refuses one read, just as the way comes near another square: it is told no later than
    // with a good one, though the reader is just over the edge, and all round the board is asked for still.
    for(const double fast:{11.0,20.0,70*mph,110*mph})for(const double beyond:{10.0,30.0,60.0,200.0})for(const double way:{0.0,90.0}) {
        double good=0;
        for(const int trouble:{0,1,2}) {                    // None; busy; refused.
            Town t;t.add(way?beyond:900,way?900:beyond);t.write();
            Drive d(t,way?-1700:900,way?900:-1700,fast,way);const auto along=[&] {return way?d.east:d.north;};
            unsigned from=0;R::Telling said=R::Nothing;double left=0;
            for(unsigned s=1;along()<beyond+200 && !said;++s) {
                if(!from && along()+fast>=-R::boxM)from=s;
                const bool now=from && s<from+3;t.card.refuse=trouble==2 && from && t.card.begins<2;
                said=d.second(trouble==1 && now);left=beyond-along();assert(!d.rule.narrow());
            }
            assert(from && said==R::Ahead && d.relay.counts().failures==(trouble==2));if(!trouble)good=left;
            assert(left==good);
        }
    }
    // Across the corner of four squares with 480 readers each, many more than the room holds: what is kept is what lies round the
    // board, there is room for it, and what is told is what the whole list gives, wherever and however fast it goes.
    Town t;std::mt19937 dice(23);const double wide=40075016.7/4096;
    for(int i=0;i<480;++i)for(const int e:{-1,0})for(const int n:{-1,0})t.add((e+dice()%10000/10000.0)*wide,(n+dice()%10000/10000.0)*wide);
    for(const double e:{-1.0,1.0})for(const double n:{-1.0,1.0})t.add(e,n);
    // And police cameras and spots not confirmed among them, which that room has place for too.
    for(int i=0;i<60;++i)for(const int e:{-1,0})for(const int n:{-1,0})t.add((e+dice()%10000/10000.0)*wide,(n+dice()%10000/10000.0)*wide,i%4?police:MappedCamera::Unconfirmed);
    t.write();std::size_t most=0;unsigned tellings=0,seconds=0,cams=0;
    for(int run=0;run<400;++run) {
        const double fast=std::vector<double>{1.4,11,20,70*mph,110*mph}[static_cast<std::size_t>(run%5)],way=dice()%360,s=std::sin(way*squares::pi/180),k=std::cos(way*squares::pi/180);
        const double past=dice()%120-60.0,before=std::min(1500.0,fast*60);   // By the corner, to one side or the other, or right over it.
        Drive d(t,past*k-before*s,-past*s-before*k,fast,way);auto memory=std::make_unique<R::Told[]>(R::most);R whole{*reinterpret_cast<R::Told(*)[R::most]>(memory.get())};
        d.rule.step(d.now-2000,{},d.relay,d.wanted);R::Fix here=d.fix();here.mps=0;d.rule.step(d.now,here,d.relay,d.wanted);d.relay.serve(d.now);   // It stood there first: its part is read.
        for(int i=0;i<2*before/fast;++i) {
            const auto a=d.second();const auto b=whole.step(d.now,d.fix(),t.all,d.wanted);assert(a==b && d.rule.tellings()==whole.tellings() && d.rule.cities()==whole.cities());tellings+=a!=R::Nothing;cams+=a && d.rule.city();++seconds;
            const double share=40075016.7*std::cos(d.fix().north*squares::pi/180)/4294967296.0;const auto at=meeting.at(d.east,d.north);const uint32_t box=static_cast<uint32_t>(R::boxM/share);
            std::size_t n=0;const auto* got=d.relay.under({at.x-box,at.y-box},{at.x+box,at.y+box},n);d.relay.serve(d.now+600);got=d.relay.under({at.x-box,at.y-box},{at.x+box,at.y+box},n);
            assert(got && n<=Drive::room && !d.relay.crowded() && d.relay.whole() && d.relay.othersWhole() && !d.rule.narrow());most=std::max(most,n);
            if(i%10)continue;
            const auto in=[&](const MappedCamera& c) {return c.kind!=MappedCamera::Unconfirmed && c.at.x>=at.x-box && c.at.x<=at.x+box && c.at.y>=at.y-box && c.at.y<=at.y+box;};
            std::size_t have=0;for(std::size_t j=0;j<n;++j)have+=in(got[j]);
            assert(have==static_cast<std::size_t>(std::count_if(t.all.all.begin(),t.all.all.end(),in)));
        }
    }
    std::printf("  from a card: %u seconds across a corner, %u told, %u of them city cameras, %zu kept at the most of %zu in the four squares\n",seconds,tellings,cams,most,t.all.all.size());
    assert(tellings>400 && cams>10);
    // Where the readers alone nearly fill the room, the city cameras go short and no reader does: each is told as with none there.
    Town full,bare;for(int i=0;i<500;++i){const double e=dice()%1400-700.0,n=dice()%1400-700.0;full.add(e,n);bare.add(e,n);}
    for(int i=0;i<300;++i)full.add(dice()%1400-700.0,dice()%1400-700.0,police);
    full.write();bare.write();unsigned readers=0;uint32_t out=0;
    for(int run=0;run<40;++run) {
        const double way=run*9.0,s=std::sin(way*squares::pi/180),k=std::cos(way*squares::pi/180);
        Drive a(full,-1200*s,-1200*k,11,way),b(bare,-1200*s,-1200*k,11,way);
        for(int i=0;i<220;++i) {
            const auto one=a.second(),other=b.second();
            assert(!a.rule.narrow() && !a.relay.crowded() && (one && !a.rule.city()?one:R::Nothing)==other && (!other || a.rule.toneDue()==b.rule.toneDue()));
            readers+=other!=R::Nothing;out=std::max(out,a.relay.counts().othersLeftOut);
        }
    }
    assert(readers>40 && out>200);
    // What is not told takes no place from what is: readers with their switch off, and spots not confirmed.
    for(const bool plates:{false,true})for(const bool manager:{false,true}) {
        Town t;for(int i=0;i<(plates?480:505);++i)t.add(-650-(i%25)*2,-600+(i/25)*50);
        for(int i=0;i<60;++i)t.add(650+(i%10)*3,500+(i/10)*20,MappedCamera::Unconfirmed);
        t.add(5,300,police);t.write();unsigned cams=0,other=0;
        Drive d(t,0,-900,20,0);d.wanted.readers=plates;
        std::vector<MappedCamera> memory(Drive::room);std::vector<uint8_t> block(512);lookout::manager::CameraCache<Card> cache(t.card,memory.data(),Drive::room,block.data(),R::askZoom);cache.card(t.head);
        for(int i=0;i<75;++i) {
            if(!manager){const auto said=d.second();cams+=said && d.rule.city();other+=said && !d.rule.city();continue;}
            d.now+=1000;d.north+=20;const auto said=d.rule.step(d.now,d.fix(),cache,d.wanted);cams+=said && d.rule.city();other+=said && !d.rule.city();
        }
        assert(cams==1 && !other && (manager?cache.othersLeftOut():d.relay.counts().othersLeftOut)==0);
    }
    {   // The other kinds' part cannot be read, and the whole card is out for three seconds at any moment of the way: every reader is told all the same.
        Town t;for(int i=0;i<28;++i)t.add(8,i*500);t.add(400,2000,police);t.write();
        for(int from=0;from<700;from+=3)for(const bool manager:{false,true}) {
            Drive d(t,0,-600,20,0);std::vector<MappedCamera> memory(Drive::room);std::vector<uint8_t> block(512);
            lookout::manager::CameraCache<Card> cache(t.card,memory.data(),Drive::room,block.data(),R::askZoom);cache.card(t.head);
            t.card.bad=t.head.second().at;unsigned told=0;
            for(int i=0;i<740;++i) {
                t.card.refuse=i>=from && i<from+3;
                if(!manager){told+=d.second()!=R::Nothing;continue;}
                d.now+=1000;d.north+=20;told+=d.rule.step(d.now,d.fix(),cache,d.wanted)!=R::Nothing;
            }
            t.card.refuse=false;t.card.bad=UINT64_MAX;assert(told==28);
        }
    }
}

// The 4.3" board, which has no GPS: the same rule, from the place a handheld says, and the card read in its own loop.
struct Manager {
    Town& town;lookout::manager::Heard hand;std::vector<MappedCamera> memory=std::vector<MappedCamera>(R::most);std::vector<uint8_t> block=std::vector<uint8_t>(512);
    std::unique_ptr<R::Told[]> told=std::make_unique<R::Told[]>(R::most);R rule{*reinterpret_cast<R::Told(*)[R::most]>(told.get()),lookout::manager::aheadFreshMs};
    lookout::manager::CameraCache<Card> readers{town.card,memory.data(),R::most,block.data(),R::askZoom};
    skateboard::core::nodelink::PositionNow p;uint32_t now=5000;double north=0;
    explicit Manager(Town& t):town(t) {readers.card(town.head);}
    void says(double mps,uint8_t marks) {
        namespace link=skateboard::core::nodelink;const uint8_t from[3]={2,0,1};
        p.marks=marks;p.latitudeE7=link::degreesE7(meeting.north+north*metre);p.longitudeE7=link::degreesE7(meeting.east);p.speedCms=static_cast<uint16_t>(mps*100);p.courseCdeg=0;++p.sequence;
        hand.take(from,p,now);
    }
    R::Telling step() {return rule.step(now,lookout::manager::aheadFix(hand,now),readers,{true,true});}
};
void onTheManager() {
    namespace link=skateboard::core::nodelink;constexpr uint8_t goes=link::HasFix|link::HasSpeed|link::HasCourse;
    Town t;for(int i=1;i<=30;++i){t.add(8,i*1000);t.add(8,i*1000-500,police);}t.write();   // A city camera half way between.
    // It hears one word in two, and none for six seconds of each thirteen. On a straight road nearly every reader is told five seconds
    // before it or more, each once. With a place good for three seconds, as the handheld has it, one in six was not.
    unsigned early=0,told=0,all=0,cams=0;std::mt19937 dice(7);
    for(const double fast:{11.0,20.0,70*mph,110*mph})for(int run=0;run<50;++run) {
        Manager m(t);std::vector<bool> said(31,false),cam(31,false);const unsigned phase=dice()%13;all+=30;
        for(unsigned s=0;m.north<30500;++s) {
            m.now+=1000;m.north+=fast;
            if((s+phase)%13>=6 && dice()%2)m.says(fast,goes);
            if(!m.step())continue;
            if(m.rule.city()){const int c=static_cast<int>((m.north+500-R::hereM-1)/1000)+1;assert(c<=30 && !cam[c]);cam[c]=true;++cams;continue;}
            const int which=static_cast<int>((m.north-R::hereM-1)/1000)+1;
            assert(which<=30 && !said[which]);said[which]=true;++told;early+=(which*1000-m.north)/fast>=5;
        }
        assert(!m.readers.failures() && !m.rule.narrow());
    }
    std::printf("  on the 4.3\" board, hearing one word in two with six seconds of silence: %u passed, %u told, %u of them five seconds before\n",all,told,early);
    assert(told*1000>=all*995 && early*100>=all*99 && cams*1000>=all*995);
    // With no place known it tells nothing: no handheld, one with no fix, one silent for ten seconds, or one that does not say it goes.
    const auto near=[](Manager& m){m.north=990;m.now+=1000;};
    {Manager m(t);near(m);assert(!m.step());}
    for(const uint8_t marks:{0,int(link::HasFix),link::HasFix|link::HasSpeed,link::HasSpeed|link::HasCourse}){Manager m(t);near(m);m.says(1.5,marks);assert(!m.step());}
    {Manager m(t);near(m);m.says(1.5,goes);assert(m.step()==R::Here);}
    {Manager m(t);near(m);m.says(1.5,goes);m.now+=9000;assert(m.step()==R::Here);}
    {Manager m(t);near(m);m.says(1.5,goes);m.now+=10000;assert(!m.step());}
    {Manager m(t);near(m);m.p.ageTenths=15;m.says(1.5,goes);m.now+=9000;assert(!m.step());}      // How old it was when it was said counts too.
    {Manager m(t);m.readers.forget();near(m);m.says(1.5,goes);assert(!m.step());}                 // The card is out, or has no such list.
}

const recon::WatchEntry makers[]={{{0x02,0x00,0x5E},"SAMSARA",24,recon::watchAlert},{{0x02,0x00,0x5F},"AXON",24,recon::watchAlert},{{0x02,0x00,0x62},"A MED",24,recon::watchWarn}};
const recon::Watchlist watched{makers,3};
const uint8_t families[]={lookout::family::Cameras,lookout::family::Cameras,lookout::family::Cameras};
using S=lookout::NetworkTracker::Sighting;
S heard(uint8_t maker,unsigned n) {return S{{0x02,0x00,maker,0x10,0,uint8_t(n)},"",6,20,1,-60};}
struct Board {
    lookout::NetworkTracker wifi;skateboard::Input input;std::unique_ptr<K> app;const skateboard::Size size;uint32_t now=0;
    explicit Board(skateboard::Size s={480,320}):size(s) {
        wifi.watch(&watched);wifi.alertAgainAfter(2);
        lookout::LookoutFeeds feeds{};feeds.watchlist=&watched;feeds.networks=&wifi.store();feeds.networkPins=&wifi.pins();feeds.families=families;feeds.familyCount=3;
        app=std::make_unique<K>(input,size,feeds);assert(app->valid());
        K::Power power{};power.battery=100;power.external=true;app->power(power,0);app->tick(0);app->perform(K::BarNearby);tick(100);clear();
    }
    void clear() {while(app->alertShowing())app->perform(K::DismissAlert);tick(now+100);}
    void tick(uint32_t ms) {now=ms;app->tick(ms);}
    void hear(uint32_t ms,const std::vector<S>& all) {assert(wifi.pass(all.data(),all.size(),ms));tick(ms);}
    std::string bar() const {return app->bannerShown()?app->bannerSays():"-";}
    skateboard::Point on() const {const auto r=skateboard::bannerBounds(size);return {r.x+r.w/2,r.y+r.h/2};}
    skateboard::Action touch(skateboard::PointerPhase phase) {return app->dispatch({phase,on(),app->generation()},true);}
};
void bar() {
    using P=skateboard::PointerPhase;
    {   // Four seconds; in no list, no count, no notice.
        Board b;const uint32_t posted=b.app->notices().posted();const auto unseen=b.app->alerts().unseen();
        b.app->mappedAhead(false,false,true);b.tick(b.now+20);assert(b.bar()=="AHEAD" && b.app->mappedTones()==1 && b.app->mappedShown());
        assert(!b.app->alertShowing() && b.app->notices().posted()==posted && !b.app->alertsTold() && !b.app->warnsTold() && b.app->alerts().unseen()==unseen && !b.app->alerts().listed(0) && !b.app->alertsNow());
        const uint32_t up=b.now;b.tick(up+3900);assert(b.bar()=="AHEAD");b.app->tick(up+4000);assert(b.bar()=="-" && !b.app->mappedShown());
        b.app->mappedAhead(false,true,false);b.tick(up+5000);assert(b.bar()=="HERE" && b.app->mappedTones()==1);
        // A tap puts it away, and nothing else with it.
        assert(!b.touch(P::Down));assert(b.touch(P::Up)==K::DismissMapped);b.app->perform(K::DismissMapped);assert(b.bar()=="-" && b.app->child()==K::Recon);
        // Held, it opens DRIVE. One that has gone by under the finger opens nothing.
        b.app->mappedAhead(false,false,false);b.tick(b.now+20);b.touch(P::Down);assert(b.app->held(5000,b.on())==K::BarDrive);
        b.app->mappedAhead(false,false,false);b.tick(b.now+20);assert(b.app->held(5000,b.on())==0);b.touch(P::Cancel);
        b.touch(P::Down);b.app->perform(b.app->held(5000,b.on()));assert(b.app->child()==K::Drive);
    }
    {   // Each kind by its name, with a sound of its own; and a reader's takes a city camera's place at once.
        const auto title=[](const Board& b) {return std::string(b.app->bannerTitle());};
        Board b;b.app->mappedAhead(true,false,true);b.tick(b.now+20);assert(title(b)=="MAPPED CITY CAM" && b.bar()=="AHEAD" && b.app->mappedCityTones()==1 && !b.app->mappedTones());
        b.app->mappedAhead(false,false,true);b.tick(b.now+20);assert(title(b)=="MAPPED ALPR" && b.app->mappedCityTones()==1 && b.app->mappedTones()==1);
        b.tick(b.now+3900);assert(title(b)=="MAPPED ALPR");b.tick(b.now+100);assert(b.bar()=="-");
        b.app->mappedAhead(true,true,false);b.tick(b.now+20);assert(title(b)=="MAPPED CITY CAM" && b.bar()=="HERE" && b.app->mappedCityTones()==1);
        // Behind something heard, the tone alone, as a reader's.
        b.hear(b.now+500,{heard(0x5F,1)});b.app->mappedAhead(true,true,true);b.tick(b.now+100);assert(b.bar()=="HIGH ALERT" && !b.app->mappedShown() && b.app->mappedCityTones()==2);
    }
    {   // A plain notice waits under it and has its own time after.
        Board b;b.app->tell("CARD","TIDY");b.tick(b.now+2000);assert(b.bar()=="TIDY");
        b.tick(b.now+1500);b.app->mappedAhead(false,false,true);b.tick(b.now+20);const uint32_t up=b.now;assert(b.bar()=="AHEAD" && b.app->notices().size()==1);
        b.tick(up+3900);assert(b.bar()=="AHEAD");b.tick(up+4000);assert(b.bar()=="TIDY");b.tick(up+7900);assert(b.bar()=="TIDY");b.tick(up+8100);assert(b.bar()=="-");
        // Put away by a tap, it leaves that notice there.
        b.app->tell("CARD","TIDY");b.app->mappedAhead(false,false,true);b.tick(b.now+20);b.app->perform(K::DismissMapped);assert(b.bar()=="TIDY");
    }
    for(const bool med:{false,true}) {   // Anything heard has the bar at once, past the mapped one and what that lay over; and one told behind it has the tone alone.
        Board b;b.app->tell("CARD","TIDY");b.app->mappedAhead(false,false,true);b.tick(b.now+20);assert(b.bar()=="AHEAD");
        b.hear(b.now+500,{heard(med?0x62:0x5F,1)});assert(b.bar()==(med?"MED ALERT":"HIGH ALERT") && !b.app->mappedShown() && b.app->notices().size()==2);
        b.app->mappedAhead(false,true,true);b.tick(b.now+500);assert(b.bar()==(med?"MED ALERT":"HIGH ALERT") && !b.app->mappedShown() && b.app->mappedTones()==2);
        // Behind one that waits behind a plain notice too.
        Board c;c.app->tell("CARD","TIDY");c.hear(c.now+500,{heard(med?0x62:0x5F,1)});assert(c.bar()=="TIDY");
        c.app->mappedAhead(false,true,true);c.tick(c.now+100);assert(c.bar()=="TIDY" && !c.app->mappedShown() && c.app->mappedTones()==1);
        c.clear();c.app->mappedAhead(false,true,true);c.tick(c.now+100);assert(c.bar()=="HERE");
        // Eight waiting, all there is room for.
        Board f;std::vector<S> many;for(unsigned n=0;n<9;++n){many.push_back(heard(med?0x62:0x5F,n));f.hear(f.now+300,many);}
        assert(f.app->notices().size()==8);f.app->mappedAhead(false,true,true);f.tick(f.now+100);assert(f.bar()==(med?"MED ALERT":"HIGH ALERT") && f.app->notices().size()==8);
    }
    for(const bool med:{false,true}) {   // And no plain notice is lost by it: each is shown after what was heard, in the order they had, for its own time.
        Board b;K::Power power{};power.battery=12;power.external=false;b.app->power(power,b.now);b.app->mappedAhead(false,false,true);b.tick(b.now+100);
        b.app->tell("POI","NOT SAVED");b.tick(b.now+100);assert(b.bar()=="AHEAD" && b.app->notices().size()==2);
        b.hear(b.now+500,{heard(med?0x62:0x5F,1)});const std::string alert=med?"MED ALERT":"HIGH ALERT";assert(b.bar()==alert);
        b.app->tell("CARD","TIDY");b.hear(b.now+100,{heard(med?0x62:0x5F,1),heard(med?0x62:0x5F,2)});   // What comes after is behind them, as ever.
        std::vector<std::pair<std::string,uint32_t>> seen;
        for(int i=0;i<600;++i){b.tick(b.now+100);if(b.bar()=="-")break;if(seen.empty() || seen.back().first!=b.bar())seen.push_back({b.bar(),0});seen.back().second+=100;}
        assert(seen.size()==5 && seen[0].first==alert && seen[1].first=="12% LEFT" && seen[2].first=="NOT SAVED" && seen[3].first=="TIDY" && seen[4].first==alert);
        for(std::size_t i=1;i<4;++i)assert(seen[i].second>=3900 && seen[i].second<=4100);
        assert(b.app->notices().empty() && !b.app->notices().dropped());
        // With what was heard gone by, a mapped reader has the bar before the plain ones that are left.
        Board c;c.app->tell("CARD","TIDY");c.app->mappedAhead(false,false,true);c.tick(c.now+20);c.hear(c.now+500,{heard(med?0x62:0x5F,1)});
        c.app->mappedAhead(false,false,false);c.tick(c.now+20);assert(c.bar()==alert && !c.app->mappedShown());c.app->perform(K::DismissAlert);assert(c.bar()=="TIDY");
        c.app->mappedAhead(false,false,false);c.tick(c.now+20);assert(c.bar()=="AHEAD");c.tick(c.now+4000);assert(c.bar()=="TIDY");
    }
    {   // A truck that has stayed ten minutes, NEAR AGAIN, takes the bar at once too.
        Board b;b.hear(1000,{heard(0x5E,1)});assert(b.bar()=="HIGH ALERT");
        for(uint32_t s=30;s<600;s+=30)b.hear(1000+s*1000,{heard(0x5E,1)});
        assert(b.bar()=="-");b.app->mappedAhead(false,false,false);b.tick(b.now+20);assert(b.bar()=="AHEAD");
        b.hear(601500,{heard(0x5E,1)});if(b.bar()!="NEAR AGAIN")b.tick(b.now+100);
        assert(b.bar()=="NEAR AGAIN" && !b.app->mappedShown());
    }
    {   // An outline with the page's ground in it, where an alert's bar is filled: in every theme, SLIME and BLOOD MOON among them, both ways up.
        struct Glass final : skateboard::Painter {
            int w,h;std::vector<uint16_t> p;Glass(skateboard::Size s):w(s.width),h(s.height),p(static_cast<std::size_t>(s.width)*static_cast<std::size_t>(s.height)) {}
            void fill(skateboard::Rect r,uint16_t c) override {for(int y=std::max(0,r.y);y<std::min(h,r.y+r.h);++y)for(int x=std::max(0,r.x);x<std::min(w,r.x+r.w);++x)p[static_cast<std::size_t>(y*w+x)]=c;}
            void text(skateboard::Rect,const char*,uint16_t,int=1) override {}
            uint16_t at(int x,int y) const {return p[static_cast<std::size_t>(y*w+x)];}
        };
        for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}})for(uint8_t theme=0;theme<lookout::themeChoices.size();++theme) {
            Board b(size);auto set=b.app->settings().values();set.theme=theme;set.crew=set.crewMore=0xFF;b.app->loadSettings(set);b.tick(b.now+50);
            const auto r=skateboard::bannerBounds(size);
            b.app->mappedAhead(false,false,false);b.tick(b.now+20);const auto& t=b.app->theme();Glass g(size);b.app->paint(g,size,t);
            assert(g.at(r.x,r.y+r.h/2)==t.bright && g.at(r.x+r.w/2,r.y)==t.bright && g.at(r.x+r.w/2,r.y+r.h-1)==t.bright && g.at(r.x+r.w/2,r.y+3)==t.background && t.bright!=t.background);
            b.hear(b.now+100,{heard(0x5F,1)});Glass a(size);b.app->paint(a,size,t);assert(a.at(r.x,r.y+r.h/2)==a.at(r.x+r.w/2,r.y+3) && a.at(r.x+r.w/2,r.y+3)!=t.background);
        }
    }
}
}
int main() {
    rule();cities();fromCard();onTheManager();bar();
    std::puts("reader ahead: ten seconds before a mapped reader at every speed, not one on the next street, once until four hours have gone, a tone a minute at most, a city camera only where no reader is, and a bar that anything heard goes before");
}
