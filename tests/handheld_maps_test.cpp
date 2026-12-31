// The handheld's own part of its card's maps and mapped plate readers (firmware/ws_c5_35/src/map_run.h), as it is written, over files in
// memory for a card: what is kept and told of a card with a map, with the list alone, with a map that is not good, and with neither. And
// with it the makers' names and the reading of a saved drive, cut out of main.cpp by the Makefile, as the three share the external memory:
// that is here as large as the board's and given out by its heap's own rule (board_heap.h). What they ask of the board has a stand-in here.
// The loop and the card's task take turns: two at once is not run. The map's drawing is not run: map_picture_test.cpp has that. Made-up
// places near 0.5,0.5, and made-up makers.
#include "board_heap.h"
#include "card_folders.h"
#include "drive_summary.h"
#include "external_memory.h"
#include "lookout_app.h"
#include "ride_capacity.h"
#include "vendor_index.h"
#include "skateboard/core/record_gate.h"
#include <atomic>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>
static uint32_t clockMs=1000;
static uint32_t millis() {return clockMs;}
static uint32_t micros() {return clockMs*1000u;}
struct {std::string all;void printf(const char* f,...) {char line[320];va_list a;va_start(a,f);std::vsnprintf(line,sizeof line,f,a);va_end(a);all+=line;}} Serial;
// The SDK's.
using portMUX_TYPE=int;
static constexpr int portMUX_INITIALIZER_UNLOCKED=0,MALLOC_CAP_SPIRAM=1,MALLOC_CAP_INTERNAL=2,MALLOC_CAP_8BIT=4;
static void portENTER_CRITICAL(int* guard) {assert(!*guard);*guard=1;}
static void portEXIT_CRITICAL(int* guard) {assert(*guard);*guard=0;}
static void vTaskDelay(int) {}
static unsigned uxTaskGetStackHighWaterMark(void*) {return 1000;}
static BoardHeap heap{lookout::memory::total};              // Says whether it is had; the bytes themselves are the computer's.
struct Taken {std::size_t bytes,at;};
static std::map<void*,Taken> taken;                        // What is held of the external memory, and the most asked for at once since it was last nought.
static std::size_t largest=0;
static void* heap_caps_calloc(std::size_t n,std::size_t bytes,int) {
    const std::size_t at=heap.take(n*bytes);
    if(at==BoardHeap::none)return nullptr;
    void* const real=std::calloc(n,bytes);taken[real]={n*bytes,at};largest=std::max(largest,n*bytes);return real;
}
static void* heap_caps_malloc(std::size_t bytes,int) {void* const at=heap_caps_calloc(1,bytes,0);if(at)std::memset(at,0xA5,bytes);return at;}
static void* heap_caps_aligned_alloc(std::size_t,std::size_t bytes,int) {return heap_caps_malloc(bytes,0);}
static void heap_caps_free(void* at) {const auto it=taken.find(at);assert(it!=taken.end());heap.give(it->second.at);taken.erase(it);std::free(at);}
static std::size_t heap_caps_get_free_size(int) {return heap.free();}
using SemaphoreHandle_t=int*;static constexpr int portMAX_DELAY=0;
static SemaphoreHandle_t xSemaphoreCreateMutex() {static int one=0;return &one;}
static void xSemaphoreTake(SemaphoreHandle_t s,int) {assert(!*s);*s=1;}
static void xSemaphoreGive(SemaphoreHandle_t s) {assert(*s);*s=0;}
struct Queue {std::size_t bytes;bool full;uint8_t of[64];};using QueueHandle_t=Queue*;
static bool xQueueReceive(QueueHandle_t q,void* to,int) {if(!q->full)return false;q->full=false;std::memcpy(to,q->of,q->bytes);return true;}
static void xQueueOverwrite(QueueHandle_t q,const void* from) {q->full=true;std::memcpy(q->of,from,q->bytes);}
static std::size_t heap_caps_get_minimum_free_size(int) {return 0;}
// The chip's unpacking: no square is unpacked here.
struct tinfl_decompressor {int nothing;};
enum tinfl_status {TINFL_STATUS_FAILED=-1,TINFL_STATUS_DONE,TINFL_STATUS_NEEDS_MORE_INPUT,TINFL_STATUS_HAS_MORE_OUTPUT};
enum {TINFL_FLAG_PARSE_ZLIB_HEADER=1,TINFL_FLAG_HAS_MORE_INPUT=2,TINFL_FLAG_COMPUTE_ADLER32=8};
static void tinfl_init(tinfl_decompressor*) {}
static tinfl_status tinfl_decompress(tinfl_decompressor*,const uint8_t*,std::size_t*,uint8_t*,uint8_t*,std::size_t*,int) {return TINFL_STATUS_FAILED;}
// The card's files, by their whole names. As on a real one, letters of either size are the same name.
using UINT=unsigned;using FSIZE_t=uint64_t;using Bytes=std::vector<uint8_t>;
enum FRESULT {FR_OK,FR_DISK_ERR,FR_NO_FILE=4,FR_NO_PATH};
enum {FA_READ=1,FA_WRITE=2,FA_CREATE_NEW=4,AM_DIR=0x10};
struct Less {bool operator()(const std::string& a,const std::string& b) const {return strcasecmp(a.c_str(),b.c_str())<0;}};
static std::map<std::string,Bytes,Less> card;
struct FIL {const Bytes* of=nullptr;std::size_t at=0;};
struct FF_DIR {std::map<std::string,Bytes,Less>::const_iterator at;};
struct FILINFO {char fname[64];int fattrib;uint64_t fsize;};
static unsigned refuse=0;                                  // The folder is refused so many times.
static FRESULT f_open(FIL* f,const char* name,int) {const auto it=card.find(name);if(it==card.end())return FR_NO_FILE;f->of=&it->second;f->at=0;return FR_OK;}
static FRESULT f_close(FIL* f) {f->of=nullptr;return FR_OK;}
static uint64_t f_size(FIL* f) {return f->of->size();}
static FRESULT f_lseek(FIL* f,FSIZE_t to) {f->at=static_cast<std::size_t>(to);return FR_OK;}
static FRESULT f_read(FIL* f,void* into,UINT bytes,UINT* got) {
    *got=static_cast<UINT>(std::min<std::size_t>(bytes,f->of->size()-std::min(f->at,f->of->size())));
    if(*got)std::memcpy(into,f->of->data()+f->at,*got);
    f->at+=*got;return FR_OK;
}
static FRESULT f_stat(const char* name,FILINFO* info) {const auto it=card.find(name);if(it==card.end())return FR_NO_FILE;info->fsize=it->second.size();return FR_OK;}
static FRESULT f_write(FIL*,const void*,UINT,UINT*) {return FR_DISK_ERR;}
static void f_unlink(const char*) {}
static bool ofMaps(const std::string& name) {return !name.compare(0,6,"/maps/");}
static FRESULT f_opendir(FF_DIR* d,const char*) {
    if(refuse){--refuse;return FR_DISK_ERR;}
    d->at=card.begin();while(d->at!=card.end() && !ofMaps(d->at->first))++d->at;
    return d->at==card.end()?FR_NO_PATH:FR_OK;
}
static FRESULT f_readdir(FF_DIR* d,FILINFO* info) {
    info->fname[0]=0;info->fattrib=0;
    if(d->at!=card.end() && ofMaps(d->at->first)){std::snprintf(info->fname,sizeof info->fname,"%s",d->at->first.c_str()+6);++d->at;}
    return FR_OK;
}
static void f_closedir(FF_DIR*) {}
// The card library's, for the makers' names.
static unsigned opened=0;
struct File {
    const Bytes* of=nullptr;std::size_t at=0;
    explicit operator bool() const {return of;}
    void close() {of=nullptr;}
    void setBufferSize(std::size_t) {}
    std::size_t size() const {return of->size();}
    bool seek(std::size_t to) {at=to;return to<=of->size();}
    std::size_t read(uint8_t* to,std::size_t bytes) {const auto n=std::min(bytes,of->size()-at);std::memcpy(to,of->data()+at,n);at+=n;return n;}
};
static constexpr int FILE_READ=0,SPI=0;
struct {
    File open(const char* name,int) {++opened;const auto it=card.find(name);return it==card.end()?File{}:File{&it->second};}
    template<class... Any> bool begin(Any...) {return false;}
} SD;
struct WsC5_35 {static constexpr int SD_CS=0;};
static const skateboard::core::Watchlist watchlist{};
// main.cpp's.
static bool uploadOnly=false;
namespace maprun {static void letGo();static void toHeap();static void* forDrive(size_t bytes);static void driveDone(void* at);}
namespace cardput {static bool busy() {return false;}}
namespace matchlog {
static std::atomic<bool> cardMounted{false},recording{false};static std::atomic<uint32_t> cardGeneration{0};
static struct {bool lost() const {return false;}} cardLoss;
struct Waits {std::size_t waiting() const {return 0;}std::size_t used() const {return 0;}};
static Waits* recOwner=nullptr;static void* gate=nullptr,*recThings=nullptr,*recTold=nullptr;
namespace capture {static Waits* ring=nullptr;}
static constexpr uint32_t fileBufferBytes=4608,cardHz=0,maxOpen=0;static constexpr const char* cardMount="";
static struct {void mounted() {}} mountRetry,cardHealth;
namespace cardlist {static bool openNow(const char*) {return false;}}
namespace folders=lookout::folders;
#include "makers_names.h"
#include "saved_drive.h"
}
namespace place {
struct Now {bool fix=false;double latitude=0,longitude=0;uint32_t ageMs=0;bool speedSaid=false;double speedMps=0;bool courseSaid=false;double courseDegrees=0;};
static Now is;static Now now() {return is;}
}
static lookout::LookoutApp* page=nullptr;
static lookout::LookoutApp& theScreen() {return *page;}
#include "../firmware/ws_c5_35/src/map_run.h"

namespace {
constexpr double metre=360/40075016.7;
// One plate reader, or one police camera and no reader, `north` metres north of 0.5,0.5, as the file has it (docs/MAPS.md, tools/make_cameras.py).
Bytes readers(double north,bool city=false) {
    const auto at=lookout::manager::squares::share(0.5+north*metre,0.5);
    std::string text="lookout-cameras=1\nsource-date=2026-12-20\narea=MADE-UP COUNTY\ncredit=(C) MADE-UP CONTRIBUTORS\n";
    text+=city?"cells=0\ncameras=0\nother-cells=1\npolice=1\nunconfirmed=0\n":"cells=1\ncameras=1\n";
    text.resize(512,'\n');Bytes f(text.begin(),text.end());
    const auto put=[&](uint32_t n) {for(int i=0;i<4;++i)f.push_back(static_cast<uint8_t>(n>>8*i));};
    put((at.y>>20)<<12|at.x>>20);put(0);put(1);f.resize(1024);
    put(at.x);put(at.y);for(const int b:{city?2:1,0,255,255,255,255,255,0})f.push_back(static_cast<uint8_t>(b));
    return f;
}
Bytes map(bool good) {
    std::string text=std::string("lookout-map-pack=")+(good?"2":"9")+"\nname=Made-up town\nsouth=0.4\nwest=0.4\nnorth=0.6\neast=0.6\nzooms=14\ncredit=(C) MADE-UP CONTRIBUTORS\n";
    text.resize(4096,'\n');return Bytes(text.begin(),text.end());
}
// Makers' names (src/vendor_index.h): so many of them, each with the same.
Bytes makers(uint32_t many,const char* name) {
    Bytes f(8+std::size_t(many)*46);std::memcpy(f.data(),"LOV1",4);
    const auto low=[&](std::size_t at,uint32_t n) {for(int i=0;i<4;++i)f[at+i]=static_cast<uint8_t>(n>>8*i);};
    low(4,many);
    for(uint32_t i=0;i<many;++i) {
        uint8_t* const at=&f[8+std::size_t(i)*46];
        at[0]=24;at[1]=static_cast<uint8_t>(i>>16);at[2]=static_cast<uint8_t>(i>>8);at[3]=static_cast<uint8_t>(i);
        std::snprintf(reinterpret_cast<char*>(at+6),40,"%s",name);
    }
    return f;
}
constexpr uint32_t packs=(lookout::memory::makersNames-8)/46;static_assert(8+packs*46==lookout::memory::makersNames);   // As many as the card packs have.
constexpr uint64_t maker(uint32_t which) {return (uint64_t(which)<<12)+1;}
// A drive of so many seconds, some 100 bytes each.
Bytes track(int seconds) {
    std::string text;
    for(int i=0;i<seconds;++i) {
        char line[128];std::snprintf(line,sizeof line,"<trkpt lat=\"%.6f\" lon=\"%.6f\"><time>2026-12-15T%02d:%02d:%02dZ</time></trkpt>\n",0.5+i*1e-4,0.5+i*1e-4,20+i/3600,i/60%60,i%60);
        text+=line;
    }
    return Bytes(text.begin(),text.end());
}
struct Board {
    skateboard::Input input;std::unique_ptr<lookout::LookoutApp> app;double north=0;
    Board() {
        app=std::make_unique<lookout::LookoutApp>(input,skateboard::Size{480,320},lookout::LookoutFeeds{});assert(app->valid());page=app.get();app->tick(clockMs);
        static Queue asked{sizeof(uint64_t),false,{}},answered{sizeof(lookout::vendor::Result),false,{}};
        matchlog::vendorLookup::requests=&asked;matchlog::vendorLookup::results=&answered;
        const bool ready=matchlog::drivefacts::begin();assert(ready);
        app->files().enableFolders();
    }
    void turn() {                                          // A tenth of a second: the loop, and the card's task between.
        clockMs+=100;app->tick(clockMs);maprun::reported(false,0);maprun::step();matchlog::drivefacts::poll(*app,false);
        // Words that the memory is short are never beside a saved drive's: it has what there is, and gives it back.
        assert(!maprun::mapRefused || maprun::roomOf.load()==maprun::Nobodys);
        cardsTurn();
    }
    void cardsTurn() {
        maprun::letGo();matchlog::drivefacts::service();matchlog::vendorLookup::service();if(matchlog::cardMounted)maprun::cardService();
    }
    void turns(int n) {while(n--)turn();}
    // With a few makers' names of its own, if it brings none: what comes after them waits for them.
    void put(std::map<std::string,Bytes,Less> files) {
        pull();files.insert({"/vendors.bin",makers(2,"SMALL")});insert(std::move(files));turns(30);
    }
    void insert(std::map<std::string,Bytes,Less> files) {card=std::move(files);matchlog::cardMounted=true;}
    void taken() {matchlog::vendorLookup::cardGone();matchlog::drivefacts::cardGone();matchlog::cardMounted=false;++matchlog::cardGeneration;}
    void pull() {if(matchlog::cardMounted)taken();turns(30);}
    // FILES, DRIVES, a drive, and its TRACK.
    void open(int number) {
        using A=lookout::LookoutApp;using F=lookout::FilesApp;
        app->perform(A::BarHome);app->perform(A::OpenMenu);app->perform(A::MenuBase+2);app->files().openRecordings();
        F::Entry folder{"",0,false,0,true};std::snprintf(folder.name,sizeof folder.name,"Drive %03d",number);
        app->filesList(&folder,1,1,0,true);app->perform(F::RowBase);assert(app->driveWanted()==number && app->driveReading());
        app->perform(F::ButtonB);assert(app->files().page()==F::Track);
    }
    void live() {if(app->child()!=lookout::LookoutApp::Drive)app->perform(lookout::LookoutApp::BarDrive);}
    // A maker's name as a page asks the card's task for it, or nothing.
    std::string name(uint32_t which) {
        namespace v=matchlog::vendorLookup;
        const uint64_t key=maker(which);xQueueOverwrite(v::requests,&key);turn();
        lookout::vendor::Result r;const bool had=xQueueReceive(v::results,&r,0);assert(had && r.key==key);return r.name;
    }
    // Stood for ten seconds, then so far north at 20 m a second. The bars told on the way.
    uint32_t drive(double metres) {
        const uint32_t before=app->mappedTones();
        for(int i=0;i<100;++i)goes(0);
        for(double d=0;d<metres;d+=2){north+=2;goes(20);}
        return app->mappedTones()-before;
    }
    void goes(double mps) {place::is={true,0.5+north*metre,0.5,0,true,mps,true,0};turn();}
    bool room() const {return maprun::room!=nullptr;}
};
using matchlog::vendorLookup::held;using matchlog::vendorLookup::ready;
unsigned said(const char* what) {unsigned n=0;for(auto at=Serial.all.find(what);at!=std::string::npos;at=Serial.all.find(what,at+1))++n;return n;}
// All but this much of the external memory, as everything not run here would have it.
struct Rest {void* at;explicit Rest(std::size_t left) : at(heap_caps_malloc(heap.free()-left,0)) {assert(at);}~Rest() {heap_caps_free(at);}};
// The board with everything in its memory, the makers' names and a map held: what is large is asked for once, whatever is opened, read, left or
// taken out after it.
void memoryKept(Board& b,const std::string& town,const std::string& list) {
    using maprun::roomOf;namespace saved=matchlog::drivefacts;namespace m=lookout::memory;
    const auto full=[&](uint32_t many,const char* name) {
        return std::map<std::string,Bytes,Less>{{"/vendors.bin",makers(many,name)},{town,map(true)},{list,readers(b.north+20000)},
                                                {"/Lookout/Drives/Drive 003/Track.gpx",track(1500)},{"/Lookout/Drives/Drive 004/Track.gpx",track(1500)}};
    };
    const auto untilNames=[&] {b.turn();for(int n=0;!ready && n<1000;++n)b.turn();assert(ready);b.turns(20);};
    b.pull();b.insert(full(packs,"FIRST"));untilNames();b.live();b.turn();
    void* const at=maprun::roomAt;const uint8_t* const names=held;assert(b.room() && names && b.app->drive().mapShown());
    // A recording's tables, and then so much of the rest that what is left is what tests/external_memory_test.cpp comes to.
    matchlog::gate=heap_caps_malloc(lookout::recordGateSlots*sizeof(skateboard::core::RecordGate::Entry),0);
    matchlog::recThings=heap_caps_malloc(262160,0);matchlog::recTold=heap_caps_malloc(4112,0);assert(matchlog::gate && matchlog::recThings && matchlog::recTold);
    const Rest others(m::leaveFree+48*1024);
    const unsigned asked=said("MAP,room=");
    // A saved drive is read in the map's room, which is then the map's again, for that drive's page.
    const auto read=[&](int number) {
        b.open(number);b.turn();assert(roomOf.load()==maprun::Drives && !b.room() && saved::reading==number);
        for(int i=0;i<40 && b.app->driveReading();++i)b.turn();
        assert(!b.app->driveReading());b.turns(3);assert(b.room() && maprun::roomAt==at && b.app->trackMapShown());
        b.live();b.turn();assert(b.app->drive().mapShown());
    };
    read(3);
    // UPLOADS opened, whose memory stays; another drive, and another. Given back and asked for, the map's room would not be had again.
    for(const std::size_t bytes:{m::uploadFound,m::uploadIo,m::uploadStack,m::uploadSecrets}){const void* const its=heap_caps_malloc(bytes,0);assert(its);}
    read(4);read(3);
    // Left while it is read: the map is back within three turns, and DRIVE says nothing of memory on the way.
    b.open(4);b.turns(3);assert(roomOf.load()==maprun::Drives);
    b.live();b.turn();assert(!maprun::mapRefused);b.turns(2);assert(b.room() && !maprun::mapRefused && b.app->drive().mapShown() && saved::reading<0);
    // Left and another opened at once, and one opened over it.
    b.open(4);b.turns(2);b.live();b.open(3);b.turn();assert(roomOf.load()==maprun::Drives && saved::reading==3);read(4);
    // The card pulled in the middle: the drive lets go of the room, and nothing goes back to the heap.
    b.open(4);b.turns(3);assert(roomOf.load()==maprun::Drives);const std::size_t left=heap.free();
    b.taken();assert(roomOf.load()==maprun::Spare && !saved::reader && !saved::pieces);
    b.turns(20);assert(heap.free()==left && !b.room() && held==names);
    b.live();
    // Another card, with as many names: they are read into the same place, and until all are there each is looked up on the card, so that none
    // is the last card's. The map is in the room it had.
    b.insert(full(packs,"SECOND"));b.turn();
    for(uint32_t i=0;i<40;++i){assert(!ready);const unsigned before=opened;const auto name=b.name(i*1000);assert(name=="SECOND" && opened==before+1);}
    untilNames();
    {const auto first=b.name(7),last=b.name(packs-1);assert(held==names && first=="SECOND" && last=="SECOND");}
    assert(b.room() && maprun::roomAt==at && b.app->drive().mapShown());
    // Taken out while they are read, and one with fewer put in: they fit, and nothing is left of the longer list.
    b.taken();b.turns(3);b.insert(full(packs,"THIRD"));b.turns(100);assert(!ready);
    b.taken();b.turns(3);b.insert(full(packs-5000,"FOURTH"));untilNames();
    {const auto last=b.name(packs-5001),over=b.name(packs-1);assert(held==names && last=="FOURTH" && over.empty());}
    // One with no names: none is told, the map comes all the same, and the next card's are had.
    b.taken();b.turns(3);{auto bare=full(packs,"");bare.erase("/vendors.bin");b.insert(std::move(bare));}b.turns(320);
    {const auto name=b.name(7);assert(!ready && name.empty() && b.room());}
    b.taken();b.turns(3);b.insert(full(packs,"FIFTH"));untilNames();
    // New ones through the cable (card_put_run.h) are read where the last were.
    card["/vendors.bin"]=makers(packs,"SIXTH");matchlog::vendorLookup::again();
    {const auto name=b.name(7);assert(name=="SIXTH" && !ready);}
    untilNames();
    {const auto name=b.name(7);assert(name=="SIXTH" && held==names);}
    assert(said("MAP,room=")==asked && maprun::roomAt==at && b.room());
    // Names that need more than the last had: that and the map's room are let go before they are asked for. With all else held the heap has no
    // place for them, though there is as much free: each is looked up on the card, and the map has a room again.
    b.taken();b.turns(3);b.insert(full(packs+1500,"SEVENTH"));b.turns(3);assert(!held && !maprun::roomHeld());
    b.turns(400);
    {const auto name=b.name(packs+1499);assert(name=="SEVENTH" && !held && heap.free()+sizeof(maprun::Room)>(packs+1500)*46+m::makersLeave);}
    assert(b.room() && !maprun::mapRefused && b.app->drive().mapShown());
    std::puts("  the names and the map's room stayed where they were through eight drives and six cards, and were let go for the seventh's names");
}
}
int main() {
    (void)maprun::wrote;(void)maprun::recorded;(void)maprun::tracked;(void)matchlog::drivefacts::leave;(void)matchlog::vendorLookup::poll;      // A recording's, the display's and the page's: not run here.
    auto board=std::make_unique<Board>();Board& b=*board;
    const std::size_t rest=lookout::memory::leaveFree+maprun::recordingOwed();
    const std::string list="/maps/Cameras.cam",town="/maps/town.map";
    // Neither: nothing is kept for them, and nothing told.
    b.put({});assert(!maprun::kept.load() && !maprun::aheadRoom.load());
    b.put({{"/maps/readme.txt",Bytes(20)}});assert(!maprun::kept.load());
    // The list and no map: a mapped reader is told as on the 4.3" board. DRIVE stays the page of the channels, and what a map
    // would take, which is most of all this, is not asked for, nor kept back from the readers' own room.
    {
        const Rest others(rest+sizeof(maprun::AheadRoom)+100*1024);
        largest=0;b.put({{list,readers(1000)}});assert(maprun::kept.load());
        assert(b.drive(1500)==1 && maprun::aheadRoom.load() && !b.room() && largest<sizeof(maprun::Room)/2);
    }
    b.app->perform(lookout::LookoutApp::BarDrive);assert(!b.app->drive().mapShown());
    std::size_t held=0;for(const auto& t:taken)held+=t.second.bytes;
    std::printf("  the list and no map: %zu bytes of external memory held, where a map's room is %zu\n",held,sizeof(maprun::Room));
    // Taken out, nothing more is told. A map that is not good beside the list is as none, and so is the folder refused once.
    b.pull();assert(!b.drive(500));
    b.put({{list,readers(3000)},{town,map(false)}});assert(b.drive(1500)==1 && !b.room());
    refuse=1;b.put({{list,readers(4500)}});assert(b.drive(1500)==1 && !b.room());
    {   // No room for a map: it is said while there is one on the card, and not of the next card, which has none.
        const Rest others(sizeof(maprun::Room)+rest-4096);
        b.put({{list,readers(9000)},{town,map(true)}});assert(maprun::mapRefused && !b.room());
        // Nor while it is not the time for one: names come through the cable are read first. Then it is said again, as it is still so.
        matchlog::vendorLookup::again();b.turns(2);assert(!maprun::mapRefused);b.turns(60);assert(maprun::mapRefused);
        b.put({{list,readers(9000)}});assert(!maprun::mapRefused && !b.room());
    }
    {   // A saved drive opened before the map has its room is read in memory of its own, and left before it has been read. Meanwhile there is
        // no room for a map, and it is not said that there is none: it is asked for once the drive's is back, and had at once.
        const Rest others(sizeof(maprun::Room)+rest+64*1024);
        b.pull();b.open(3);b.insert({{"/vendors.bin",makers(2,"SMALL")},{town,map(true)},{"/Lookout/Drives/Drive 003/Track.gpx",track(3000)}});
        b.app->perform(lookout::LookoutApp::BarHome);b.open(3);b.turns(2);
        assert(maprun::driveOwn.load() && !maprun::roomHeld() && b.app->driveReading());b.turns(8);assert(maprun::driveOwn.load());
        b.live();b.turn();assert(!maprun::mapRefused && !maprun::roomHeld());
        b.turns(2);assert(!maprun::mapRefused && b.room() && b.app->drive().mapShown());
    }
    memoryKept(b,town,list);
    // A map alone has its room and tells of none; with the list both are there; and with the list alone again there is no map, its room spare.
    b.put({{town,map(true)}});assert(b.room() && !b.drive(500) && b.app->drive().mapShown());
    b.put({{list,readers(b.north+1000)},{town,map(true)}});assert(b.room() && b.drive(1500)==1);
    b.put({{list,readers(b.north+1000)}});assert(!b.room() && b.drive(1500)==1 && !b.app->drive().mapShown() && maprun::roomOf.load()==maprun::Spare);
    // A list of police cameras alone is told from too, with the sound that is theirs; and each switch stops its own and not the other's.
    const auto cams=[&] {const uint32_t before=b.app->mappedCityTones();const uint32_t readersToo=b.drive(1500);assert(!readersToo);return b.app->mappedCityTones()-before;};
    b.put({{list,readers(b.north+1000,true)}});assert(cams()==1);
    const auto set=[&](bool plates,bool city) {auto v=b.app->settings().values();v.mappedReaders=plates;v.mappedCityCams=city;b.app->loadSettings(v);};
    set(false,true);b.put({{list,readers(b.north+1000,true)}});assert(cams()==1);b.put({{list,readers(b.north+1000)}});assert(!cams());
    set(true,false);b.put({{list,readers(b.north+1000,true)}});assert(!cams());b.put({{list,readers(b.north+1000)}});assert(b.drive(1500)==1);
    std::puts("the handheld's maps and mapped readers: with a map, with the list alone, and with neither");
}
