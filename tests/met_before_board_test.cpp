// The 4.3" board's own part of "heard on earlier drives" (firmware/s31_43c_manager/main/manager_met_run.h), as it is written, over a
// folder for a card. What it asks of the board has a stand-in here, and nothing else has: its files are plain file calls, and its card
// is watched by the board's own rules (manager_mount.h). A turn of the card's task is made in the order manager.cpp's run() has it,
// with that task's own drive files and match lines. Made-up places near 0.5,0.5 and made-up addresses, locally administered.
#include "manager_drive_files.h"
#include "manager_matches.h"
#include "manager_mount.h"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
// The SDK's.
struct StaticSemaphore_t {bool held=false;};
using SemaphoreHandle_t=StaticSemaphore_t*;
using portMUX_TYPE=int;
static constexpr int portMUX_INITIALIZER_UNLOCKED=0,pdTRUE=1,portMAX_DELAY=-1,MALLOC_CAP_SPIRAM=1;
static SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* room) {return room;}
static int xSemaphoreTake(SemaphoreHandle_t s,int wait) {if(s->held){assert(!wait);return 0;}s->held=true;return pdTRUE;}
static void xSemaphoreGive(SemaphoreHandle_t s) {assert(s->held);s->held=false;}
static void portENTER_CRITICAL(int* guard) {assert(!*guard);*guard=1;}
static void portEXIT_CRITICAL(int* guard) {assert(*guard);*guard=0;}
static void* heap_caps_malloc(std::size_t bytes,int) {return std::malloc(bytes);}
static void* heap_caps_aligned_alloc(std::size_t,std::size_t bytes,int) {return std::malloc(bytes);}
static void heap_caps_free(void* at) {std::free(at);}
static uint32_t clockMs=1000;
static uint32_t millis() {return clockMs;}
// manager_mount_run.h's, without the slot.
namespace cardmount {
static constexpr const char* root="build/met-board-card";
static lookout::manager::CardGate gate;static lookout::manager::CardWatch watch;static unsigned refusals=0;
static bool usable() {return watch.usable();}
static void notBegun(unsigned writer) {watch.notBegun(writer);}
static void refused(unsigned writer,unsigned stage,int error) {++refusals;watch.refused(writer,stage,error);}
static void took(unsigned writer,uint32_t now) {watch.took(writer,now);}
}
#include "manager_met_run.h"
using namespace lookout;
namespace nl=skateboard::core::nodelink;
namespace fs=std::filesystem;
namespace {
const std::string root=cardmount::root,file=root+met::path;
struct Address {uint8_t b[6];};
Address thing(unsigned n) {return {{0x02,0,0,0,static_cast<uint8_t>(n>>8),static_cast<uint8_t>(n)}};}
// The board, from its start: run()'s state, and a turn of it.
struct Board {
    manager::Record record{nullptr,0};
    std::vector<uint32_t> thingsRoom=std::vector<uint32_t>(1024),toldRoom=std::vector<uint32_t>(1024);
    drives::Distinct things{thingsRoom.data(),1024},told{toldRoom.data(),1024};
    std::vector<char> points=std::vector<char>(4096);
    manager::DriveFiles drive{cardmount::root,points.data(),points.size(),&things,&told};
    bool rows=false,lostUnder=false;int folder=0;
    uint32_t utc=1797285420;                                   // 2026-12-14 21:57, UTC.
    static constexpr uint8_t hand[3]={2,0,9};
    Board() {assert(!metbefore::held.load());metbefore::begin();assert(metbefore::held.load());}
    ~Board() {pull();metbefore::Held* h=metbefore::held.exchange(nullptr);h->~Held();heap_caps_free(h);}   // As a power cut: what was in memory is gone.
    void put() {cardmount::watch.mounted(clockMs);cardmount::gate.opened();}
    void pull() {if(!cardmount::usable())return;cardmount::gate.shut();if(rows){rows=false;drive.cardLost();lostUnder=true;}metbefore::cardGone();cardmount::watch.letGo();}
    // A turn: where the handheld is, in metres north of 0.5,0.5 (`fixed`: it knows), whether it records, and what is told in it.
    void turn(double metres,bool recording,std::initializer_list<unsigned> tells={},bool fixed=true,const char* list="MADE UP",const char* tier="ALERT") {
        clockMs+=1000;++utc;const uint32_t now=clockMs;
        nl::PositionNow p;p.marks=static_cast<uint8_t>((fixed?nl::HasFix|nl::HasTime:0)|(recording?nl::Recording:0));p.utc=utc;
        if(fixed){p.latitudeE7=nl::degreesE7(0.5+metres/111320);p.longitudeE7=nl::degreesE7(0.5);}
        const uint32_t before=record.counts().places;record.place(hand,p,now);
        const bool followed=record.counts().places!=before;
        drive.position(p,followed,now);if(followed)metbefore::at(p);
        const bool wanted=record.wanted(now);
        if(!wanted)lostUnder=false;
        if(wanted && !rows && cardmount::usable()) {
            rows=true;if(!lostUnder)metbefore::began();
            lostUnder=false;drive.began(folder++,now,{});
        }
        if(drive.open() || lostUnder){skateboard::core::wigle::Stamp at;if(record.stamp(now,at)){if(drive.open())drive.dated(at);metbefore::known(at);}}
        if(rows && !wanted){rows=false;drive.ended({});}
        for(unsigned n:tells) {
            char text[96];const Address a=thing(n);
            const int length=std::snprintf(text,sizeof text,"%u,WIFI,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,,,-50,,\n",unsigned(now),list,tier,a.b[0],a.b[1],a.b[2],a.b[3],a.b[4],a.b[5]);
            if(drive.open() || lostUnder)metbefore::told(text,static_cast<size_t>(length));
        }
        if(!wanted && !rows)metbefore::ended(now);
        metbefore::cardService(now,true);
    }
    // Ten minutes on, the receiver's time: two drives begun in one minute are one here.
    void later() {utc+=600;}
    // A whole drive as far as `metres` and home again.
    void ride(double metres,std::initializer_list<unsigned> tells) {
        later();turn(0,true);turn(0,true,tells);turn(metres/2,true);turn(metres,true);turn(0,true);turn(0,false);turn(0,false);
    }
    unsigned on(unsigned n,met::Found* all=nullptr) {met::Found f;const bool said=metbefore::ask(thing(n).b,false,f);assert(said && f.now);if(all)*all=f;return f.drives;}
};
std::size_t records() {return fs::exists(file)?fs::file_size(file)/sizeof(met::Record):0;}
met::Record nth(std::size_t n) {met::Record r;std::ifstream in(file,std::ios::binary);in.seekg(static_cast<long>(n*sizeof r));in.read(reinterpret_cast<char*>(&r),sizeof r);assert(in && r.good());return r;}
void fresh() {fs::remove_all(root);fs::create_directories(root+"/Lookout/Drives");}

void drivesAndTheFile() {
    fresh();
    {
        Board b;b.put();
        b.ride(400,{1});assert(!records());                    // Four hundred metres off at the furthest.
        const uint32_t began=(b.utc+601-uint32_t(met::epoch))/60;
        b.ride(800,{1,2});assert(records()==2 && nth(0).minutes()==began && b.on(1)==0);
        // What is not remembered: a flood's address, a Pwnagotchi's, and what is marked only.
        b.later();b.turn(0,true);b.turn(900,true,{5},true,"DEAUTH FLOOD");b.turn(900,true,{6},true,"PWNAGOTCHI");b.turn(900,true,{7},true,"MADE UP","CORROBORATE");
        b.turn(900,true,{8},true,"MADE UP","WARN");b.turn(0,false);b.turn(0,false);
        assert(records()==3 && nth(2).key==drives::Distinct::key(thing(8).b,false));       // Added to the end, and the rest is as it was.
        assert(b.on(1)==1 && b.on(8)==0);b.later();b.turn(0,true);assert(b.on(8)==1);       // The latest is not an earlier one until the next begins.
        assert(!cardmount::refusals && metbefore::shown.counts.appended==3 && metbefore::shown.counts.records==3);
        metbefore::line();
    }
    {
        Board b;assert(b.on(1)==0);b.put();b.turn(0,false);    // The board restarted.
        met::Found f;assert(b.on(1,&f)==1 && b.on(2)==1 && f.last==nth(0).minutes() && !f.atLeast);
        // The page never waits: while the card's task has the table it cannot be said.
        auto& lock=metbefore::held.load()->table;lock.enter();assert(!metbefore::ask(thing(1).b,false,f));lock.leave();
        // A handheld without a fix says no place, though its frame has a nought in it.
        b.later();b.turn(0,true,{1},false);b.turn(0,true);b.turn(100,true);b.turn(0,true,{},false);b.turn(0,false);b.turn(0,false);assert(records()==3);
        // Deleting a drive's file is no matter; deleting this one forgets it all.
        metbefore::deleted("/Lookout/Drives/Drive 001/Sightings.csv");assert(b.on(1)==1);
        fs::remove(file);metbefore::deleted(met::path);assert(b.on(1)==0);
        b.ride(800,{4});assert(records()==1);
    }
}
// The card goes from under a drive and comes back: one drive, with what was told and where it was in between.
void aCardPulled() {
    fresh();
    Board b;b.put();
    b.turn(0,true);b.turn(0,true);b.turn(400,true,{1});b.pull();   // The place that begins a drive comes before it: the next is its first.
    b.turn(450,true,{2});assert(b.lostUnder && !records());
    b.put();b.turn(480,true,{3});b.turn(700,true);b.turn(700,false);b.turn(700,false);
    assert(records()==3);for(unsigned i=0;i<3;++i)assert(nth(i).key==drives::Distinct::key(thing(i+1).b,false) && nth(i).minutes()==nth(0).minutes());
    // Furthest off, and dated, while none was in.
    b.later();b.turn(0,true,{},false);b.pull();b.turn(0,true,{4});b.turn(900,true);b.put();b.turn(0,true);b.turn(0,false);b.turn(0,false);
    assert(records()==4);
    // Stopped while none was in: it goes to the card that is put in after. What is told once it is over is no drive's.
    b.later();b.turn(0,true);b.turn(0,true);b.turn(900,true);b.pull();b.turn(900,true,{5});b.turn(900,false);b.turn(900,false,{6});assert(records()==4);
    b.put();b.turn(900,false);assert(records()==5 && nth(4).key==drives::Distinct::key(thing(5).b,false));
}
// The most this board's table holds, and the plus where the file has more.
void theMost() {
    for(unsigned over:{0u,1u}) {
        fresh();
        {
            std::ofstream out(file,std::ios::binary);
            for(unsigned i=0;i<4096+over;++i){const met::Record r=met::Record::of(i%2?drives::Distinct::key(thing(1).b,false):i+1000,i/2+1);out.write(reinterpret_cast<const char*>(&r),sizeof r);}
        }
        Board b;b.put();for(int i=0;i<4;++i)b.turn(0,false);
        met::Found f;assert(b.on(1,&f)==2048 && f.atLeast==(over!=0) && metbefore::shown.counts.room==4096);
        assert(records()==4096+over);
    }
}
// A folder that cannot be written in is a file not begun, and a write that is refused marks the card, as any other writer's.
void trouble() {
    fresh();
    Board b;b.put();fs::remove_all(root+"/Lookout");
    b.ride(800,{1});assert(metbefore::shown.counts.refused && cardmount::watch.error() && cardmount::usable() && !cardmount::refusals);
    metbefore::Card card;card.writing=true;card.file=open((root+"/none").c_str(),O_RDONLY|O_CREAT,0666);assert(card.file>=0);   // One that may only be read.
    assert(!card.write(0,"made up",8) && cardmount::refusals==1 && !cardmount::usable());close(card.file);
}
}
int main() {
    drivesAndTheFile();aCardPulled();theMost();trouble();
    fs::remove_all(root);
    std::puts("met before, the 4.3\" board's part: drives, a card pulled, the most it holds and trouble: pass");
}
