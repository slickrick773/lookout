// The map under DRIVE on this board: the card's maps read, their squares put into the picture, and the page told
// (src/map_picture.h, src/manager_way.h, src/drive_app.h). Included by main.cpp after card_put_run.h.
//
// Who does what. The card's own task reads each map's manifest once for each mount, and then one square a pass, after
// every writer has had its turn; the loop says what it wants, draws from the picture, and owns the memory. Neither
// waits for the other:
//   - Packs: two, each with a word that says whose it is. The card's task fills one that is its own and gives it over;
//     the loop gives it back once the picture and the page have let go of it.
//   - The picture, the unpacking's room and the plate readers' are one block (Room), some 500 KB of external memory. The loop asks the heap for it once
//     a card with a map is in, and from then on it is kept: what else needs it for a while is lent it (RoomOf). The loop takes it from
//     the page before it hands it over, and the card's task, the only other that touches it, takes it over between two squares.
// Plate readers as mapped (`/maps/cameras.cam`, src/map_cameras.h) are marked over the map: mapped, never heard. What the
// list says of itself is read with the manifests and goes with the packs; its part under the map is read in a pass of its own.
// A saved drive's map has the same marks from the same room: one page has the squares and the marks at a time (LookoutApp::stepTrack).
// It never stands in the way of what else needs that memory: it waits until the makers' names are held, leaves room for
// all a first recording will ask for, is lent to a saved drive while that is read, and is not there at all in a
// start that only sends or updates. Without it DRIVE is the page it was, and when it was refused says so where MAP would be.
// The same list tells that a mapped plate reader or city camera is just ahead (src/reader_ahead.h), with or without a map on the card, on every page and while a saved drive is
// read: its own small room (AheadRoom), taken once and only where the map's and all it leaves stay free, is not the map's. The
// card's task reads for it as for the map. Without that room nothing is told of mapped cameras, SETTINGS says so, and all else is as it was.
//
// Maps in one file only (`/maps/<name>.map`): a folder of thousands of squares is passed by. Files are opened through
// FatFs itself, one at a time and never from one pass to the next, so the card library's count of open files (maxOpen)
// is as it was. The way on the map is this handheld's own: of a recording, the points its track gets; with none, only
// where the board is, and a finished drive's stays until the board has left its end (src/driven_way.h). The serial port gets counts, never a place or a map's name.
#pragma once
#include <miniz.h>
#include "skateboard/presentation.h"
#include "driven_way.h"
#include "external_memory.h"
#include "manager_way.h"
#include "map_cameras.h"
#include "map_picture.h"
#include "reader_ahead.h"
#include "way_heading.h"
namespace maprun {
namespace manager=lookout::manager;namespace packs=manager::packs;namespace picture=manager::picture;
constexpr const char* folder="/maps",*readersFile="/maps/cameras.cam",*readersName=readersFile+6;   // The last: without the folder.
constexpr size_t readersMost=1024;                         // Plate readers kept for the part of the map shown: 849 in the densest nine squares of the list this was sized by.
constexpr size_t leaveFree=lookout::memory::leaveFree;     // External memory left beside the map, at the least: src/external_memory.h.
constexpr uint32_t askEveryMs=5000,restMs=1000,sayEveryMs=10000;
constexpr size_t rowsBehind=16*1024;                       // So much of a recording waiting for the card, and no square is read.
struct Guard {
    static inline portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;   // Not in external memory, where the picture is.
    void enter() {portENTER_CRITICAL(&lock);}
    void leave() {portEXIT_CRITICAL(&lock);}
};
using Picture=manager::MapPicture<Guard>;
static FIL* theFile() {static FIL* file=static_cast<FIL*>(heap_caps_calloc(1,sizeof(FIL),MALLOC_CAP_SPIRAM));return file;}
static void breathe();static size_t recordingOwed();
// The list's own reads, the card's task's: the file open for a run of them, between two squares.
static std::atomic<uint32_t> readersUs{0};
struct ReaderFile {
    uint32_t began=0;
    bool begin() {
        began=micros();
        return theFile() && matchlog::cardMounted && f_open(theFile(),readersFile,FA_READ)==FR_OK;
    }
    bool read(uint64_t offset,void* into,size_t bytes) {
        breathe();UINT got=0;
        return matchlog::cardMounted && f_lseek(theFile(),static_cast<FSIZE_t>(offset))==FR_OK && f_read(theFile(),into,bytes,&got)==FR_OK && got==bytes;
    }
    void end() {f_close(theFile());readersUs.store(micros()-began);}
};
static ReaderFile readerFile;
using Readers=manager::CameraRelay<Guard,ReaderFile>;
struct Room {
    Room() {}                                              // Nothing is cleared: a cell is drawn only once it is whole.
    uint8_t packed[picture::packedBytes],dictionary[picture::dictionaryRoom];
    tinfl_decompressor unpacker;
    uint16_t cells[picture::bytes/2];
    Picture shown{cells,picture::most};
    uint8_t block[manager::cameras::block];manager::MappedCamera mapped[2*readersMost];
    Readers readers{readerFile,mapped,readersMost,block};
};
// For what is just ahead: the plate readers of the few small squares round the board, a quarter of one of the list's own in all below
// 49 degrees, and in the room they leave the police and city cameras. The four of those they can lie across hold 502 readers at the
// densest of that list, so no reader in it wants for room; where so many are, some city cameras may (city_out= on MAPAHEAD).
struct AheadRoom {
    static constexpr size_t readersMost=512;
    uint8_t block[manager::cameras::block];manager::MappedCamera mapped[2*readersMost];lookout::ReaderAhead::Told told[lookout::ReaderAhead::most];
    Readers readers{readerFile,mapped,readersMost,block,lookout::ReaderAhead::askZoom};
    lookout::ReaderAhead rule{told};
};
static std::atomic<AheadRoom*> aheadRoom{nullptr};         // Made by the loop, and there from then on.
static std::atomic<uint32_t> aheadCard{0};                 // Which mount its list is of.
enum Whose : uint8_t {OfCard,Given,OfLoop};
// What stays once a card with a map, or with the list of plate readers, has been in.
struct Kept {
    manager::Packs packs[2];manager::cameras::Header readers[2];manager::cameras::Words readersWords;std::atomic<uint8_t> whose[2]{};uint32_t card[2]{};
    manager::Way way;manager::MapTrail track;                  // DRIVE's, and the saved drive's on FILES' TRACK page: the picture is one's at a time.
    lookout::SettingsApp::AboutLine about[manager::Packs::linesMost+manager::cameras::aboutMost]{};
};
static std::atomic<Kept*> kept{nullptr};                   // Made by the card's task.
static std::atomic<Room*> filling{nullptr};
// Whose the picture's room is, one at a time. It is not given back to the heap for a saved drive or a card taken out: the hole it leaves is a
// little too small for the heap to take it from again, and a second place for it is not always there (src/external_memory.h).
//   Nobodys: the heap has it. The loop alone asks for it.   Loops: the picture is in it.
//   Handed: the loop has done with it, the card's task may yet be at a square of it, and says when it is not.
//   Spare: nothing is in it. Whoever moves it on from here has it, the loop for the picture or the card's task.
//   Drives: a saved drive is read in it, by the card's task.   Going: on its way to the heap, for makers' names that need more than they have.
enum RoomOf : uint8_t {Nobodys,Loops,Handed,Spare,Drives,Going};
static std::atomic<uint8_t> roomOf{Nobodys};static void* roomAt=nullptr;
static std::atomic<bool> driveOwn{false};                  // A saved drive is read in memory of its own, as there was no such room: the loop does not ask beside it.
static bool moved(uint8_t from,uint8_t to) {return roomOf.compare_exchange_strong(from,to,std::memory_order_acq_rel);}
static bool roomHeld() {return roomOf.load(std::memory_order_acquire)!=Nobodys;}
static std::atomic<bool> onGlass{false},namesAwaited{true};
static std::atomic<uint32_t> readersCard{0};               // Which mount the list the picture's marks are read from is of.
// What the squares cost since the last line, by the card's task; and how long one write to the display took, by the loop.
static std::atomic<uint32_t> timed{0},cardUs{0},cardWorst{0},unpackUs{0},unpackWorst{0},stoodBack{0},stackLeft{0},leastFree{UINT32_MAX};
static uint32_t writeWorst=0;
static void most(std::atomic<uint32_t>& to,uint32_t v) {uint32_t old=to.load();while(v>old && !to.compare_exchange_weak(old,v)){}}
static void lookFree() {const uint32_t v=heap_caps_get_free_size(MALLOC_CAP_INTERNAL);uint32_t old=leastFree.load();while(v<old && !leastFree.compare_exchange_weak(old,v)){}}
static void wrote(uint32_t us) {writeWorst=std::max(writeWorst,us);}

// ---- The card's task.
static uint32_t breathAt=0,breathUs=0;
// This task goes before the loop, which draws: a tick's pause every few milliseconds lets the display have the bus and the chip.
static void breathe() {
    const uint32_t now=micros();
    if(now-breathAt<6000)return;
    vTaskDelay(1);breathAt=micros();breathUs+=breathAt-now;
}
struct Files {
    FIL* file=nullptr;uint32_t us=0;
    bool open(const packs::Pack& pack) {
        char name[48];std::snprintf(name,sizeof name,"%s/%s.map",folder,pack.folder);
        const uint32_t began=micros();
        const bool good=matchlog::cardMounted && f_open(file,name,FA_READ)==FR_OK;
        us+=micros()-began;
        return good;
    }
    void close() {f_close(file);}
    uint64_t bytes() {return f_size(file);}
    size_t read(uint64_t at,uint8_t* into,size_t bytes) {
        breathe();
        const uint32_t began=micros();UINT got=0;
        const bool good=f_lseek(file,static_cast<FSIZE_t>(at))==FR_OK && f_read(file,into,bytes,&got)==FR_OK;
        us+=micros()-began;
        return good?got:0;
    }
};
struct Inflate {
    tinfl_decompressor* room;
    void begin() {tinfl_init(room);}
    picture::Step step(const uint8_t* in,size_t& inBytes,bool more,uint8_t* dictionary,size_t at,size_t& outBytes) {
        breathe();
        switch(tinfl_decompress(room,in,&inBytes,dictionary,dictionary+at,&outBytes,TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_COMPUTE_ADLER32|(more?TINFL_FLAG_HAS_MORE_INPUT:0))) {
        case TINFL_STATUS_DONE: return picture::Step::Done;
        case TINFL_STATUS_NEEDS_MORE_INPUT: return picture::Step::More;
        case TINFL_STATUS_HAS_MORE_OUTPUT: return picture::Step::Full;
        default: return picture::Step::Broken;
        }
    }
};
// The makers' names are asked for first: until they are held, or it is known that they will not be, there is no map.
static bool namesSettled() {
    namespace names=matchlog::vendorLookup;
    return names::loadCard==matchlog::cardGeneration.load() && (names::ready || (!names::loading && names::loadTries>=names::mostTries));
}
// The maps on the card, one manifest a pass, once for each mount.
struct Reading {char names[24][packs::folderMost+1];unsigned count=0,at=0,failed=0;bool readers=false,listed=false;uint32_t card=0,began=0;int into=-1;char text[packs::manifestMost];};
static Reading* reading=nullptr;
static void endReading(uint8_t whose) {
    if(reading->into>=0)kept.load()->whose[reading->into].store(whose,std::memory_order_release);
    heap_caps_free(reading);reading=nullptr;
}
// True while there is something to do for it. Kept out of the task's own frame: a directory's entry is large.
__attribute__((noinline)) static bool look() {
    static uint32_t readFor=UINT32_MAX,triedFor=UINT32_MAX,triedAt=0;static uint8_t tries=0;
    const bool in=matchlog::cardMounted.load(),settled=in && namesSettled();const uint32_t card=matchlog::cardGeneration.load(),now=millis();
    namesAwaited.store(!settled);
    if(reading && (!in || card!=reading->card))endReading(OfCard);
    if(!settled || !theFile())return false;
    if(!reading) {
        if(card==readFor)return false;
        if(card!=triedFor){triedFor=card;tries=0;}
        if(tries && now-triedAt<askEveryMs)return false;
        triedAt=now;++tries;
        const bool last=tries>=3;
        void* at=heap_caps_malloc(sizeof(Reading),MALLOC_CAP_SPIRAM);
        if(!at){if(last)readFor=card;return false;}
        reading=new(at) Reading;reading->card=card;reading->began=now;
        FF_DIR dir{};const auto opened=f_opendir(&dir,folder);
        if(opened==FR_OK) {
            FILINFO info{};FRESULT result;
            while((result=f_readdir(&dir,&info))==FR_OK && info.fname[0]) {
                const size_t length=info.fattrib&AM_DIR?0:packs::fileNamed(info.fname);
                if(length && reading->count<std::size(reading->names))std::snprintf(reading->names[reading->count++],sizeof reading->names[0],"%.*s",static_cast<int>(length),info.fname);
                reading->readers|=!(info.fattrib&AM_DIR) && !strcasecmp(info.fname,readersName);
            }
            f_closedir(&dir);
            reading->failed=result!=FR_OK;
        } else reading->failed=opened!=FR_NO_PATH && opened!=FR_NO_FILE;
        if((!reading->count && !reading->readers) || (reading->failed && !last)) {    // No maps and no list, or the card would not say.
            if(!reading->failed || last)readFor=card;
            endReading(OfCard);
            return false;
        }
        if(!kept.load())if(void* room=heap_caps_aligned_alloc(alignof(Kept),sizeof(Kept),MALLOC_CAP_SPIRAM))kept.store(new(room) Kept,std::memory_order_release);
        if(!kept.load()){if(last)readFor=card;endReading(OfCard);return false;}
        return true;
    }
    Kept& k=*kept.load();Reading& r=*reading;
    if(r.into<0) {                                         // The loop gives the last card's back within a turn of its own.
        for(int i=0;i<2 && r.into<0;++i)if(k.whose[i].load(std::memory_order_acquire)==OfCard)r.into=i;
        if(r.into<0)return true;
        k.packs[r.into].clear();k.readers[r.into]={};
    }
    if(r.at<r.count) {
        const char* one=r.names[r.at++];char name[48];std::snprintf(name,sizeof name,"%s/%s.map",folder,one);
        UINT have=0;
        if(f_open(theFile(),name,FA_READ)!=FR_OK){++r.failed;return true;}
        const uint64_t takes=f_size(theFile());
        if(f_read(theFile(),r.text,sizeof r.text,&have)==FR_OK)k.packs[r.into].add(one,r.text,have,packs::oneFile,takes);else ++r.failed;
        f_close(theFile());
        return true;
    }
    if(!r.listed) {                                        // The list of mapped plate readers, after the maps. Not there, or not good: none.
        r.listed=true;UINT have=0;
        const auto opened=f_open(theFile(),readersFile,FA_READ);
        if(opened==FR_OK) {
            const uint64_t takes=f_size(theFile());
            if(f_read(theFile(),r.text,manager::cameras::block,&have)==FR_OK)manager::cameras::parse(r.text,have,takes,k.readers[r.into]);else ++r.failed;
            f_close(theFile());
        } else if(opened!=FR_NO_FILE)++r.failed;
        return true;
    }
    const auto& p=k.packs[r.into];const bool again=r.failed && tries<3;
    Serial.printf("MAP,files=%u,packs=%u,refused=%lu,over=%lu,failed=%u,again=%d,squares=%lu,megabytes=%lu,took_ms=%lu\n",r.count,static_cast<unsigned>(p.count()),static_cast<unsigned long>(p.refused()),
                  static_cast<unsigned long>(p.over()),r.failed,again,static_cast<unsigned long>(p.squares()),static_cast<unsigned long>(p.bytes()/1000000ull),static_cast<unsigned long>(now-r.began));
    if(!again)readFor=card;
    k.card[r.into]=card;
    endReading(!again && (p.count() || k.readers[r.into].any)?Given:OfCard);    // The list alone is given too: what is ahead is told without a map.
    return false;
}
// Between two squares, and before a saved drive is read: the room the loop has done with is let go of here too.
static void letGo() {
    if(roomOf.load(std::memory_order_acquire)==Handed){static_cast<Room*>(roomAt)->~Room();roomOf.store(Spare,std::memory_order_release);}
}
// For makers' names that need more than they have: they come first. The loop asks for it again once they are settled.
static void toHeap() {
    letGo();
    if(moved(Spare,Going)){heap_caps_free(roomAt);roomOf.store(Nobodys,std::memory_order_release);}
}
// Where a saved drive is read: in the picture's room, or with none in as much of its own, if all that is to be left is left.
static void* forDrive(size_t bytes) {
    letGo();
    if(moved(Spare,Drives))return roomAt;
    driveOwn.store(true);
    const size_t free=heap_caps_get_free_size(MALLOC_CAP_SPIRAM),wants=bytes+leaveFree+recordingOwed();
    void* at=free>=wants?heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM):nullptr;
    if(!at){driveOwn.store(false);Serial.printf("DRIVE,room=0,wanted=%u,psram_free=%u\n",static_cast<unsigned>(wants),static_cast<unsigned>(free));}
    return at;
}
static void driveDone(void* at) {
    if(!at || moved(Drives,Spare))return;
    heap_caps_free(at);driveOwn.store(false);
}
// Anything that comes before a map: a file through the cable, the makers' names, rows or frames that wait for the card.
static bool standBack() {
    return ::cardput::busy() || matchlog::vendorLookup::loading || matchlog::cardLoss.lost() ||
           (matchlog::recOwner && matchlog::recOwner->waiting()>rowsBehind) || (matchlog::capture::ring && matchlog::capture::ring->used()>64*1024);
}
// The last thing of each pass: the writers have been served.
__attribute__((noinline)) static void cardService() {
    if(::uploadOnly)return;
    if(look())return;
    static uint32_t restFrom=0;static bool resting=false;
    Room* room=filling.load(std::memory_order_acquire);
    AheadRoom* ahead=aheadRoom.load(std::memory_order_acquire);
    if((!room && !ahead) || !matchlog::cardMounted)return;
    const bool seen=onGlass.load();
    if(resting && millis()-restFrom<restMs)return;
    resting=false;
    if(standBack()){if(seen)stoodBack.fetch_add(1,std::memory_order_relaxed);return;}
    breathAt=micros();
    if(ahead && aheadCard.load()==matchlog::cardGeneration.load() && ahead->readers.serve(millis()))return;
    if(!room)return;
    // The plate readers whatever page is open: a few blocks, and only where a part of the map not read yet begins.
    if(readersCard.load()==matchlog::cardGeneration.load() && room->readers.serve(millis()))return;
    if(!seen)return;
    Files files;files.file=theFile();Inflate inflate{&room->unpacker};
    const uint32_t failed=room->shown.count(picture::Got::Card),began=breathAt=micros();breathUs=0;
    if(!picture::fillOne(room->shown,files,inflate,room->packed,room->dictionary))return;
    const uint32_t unpacking=micros()-began-files.us-breathUs;
    timed.fetch_add(1);cardUs.fetch_add(files.us);unpackUs.fetch_add(unpacking);most(cardWorst,files.us);most(unpackWorst,unpacking);
    stackLeft.store(uxTaskGetStackHighWaterMark(nullptr));lookFree();
    if(room->shown.count(picture::Got::Card)!=failed){resting=true;restFrom=millis();}   // A card that fails is not asked at once again.
}

// ---- The loop.
static Room* room=nullptr;static int inUse=-1;              // The picture, and which of the packs it is of.
static bool stale=false;static uint32_t changedAt=0,elapsedSaid=0;
#ifdef LOOKOUT_MAP_DRIVE_BENCH
// Bench only: the map goes by under the page as in a car, in a wide loop round where the board is. What is moved is the part
// of the map asked for and drawn, here between the page and the picture, and nothing else: the way, the
// recording, the phone and the other boards have the true place.
struct Circle final : manager::Squares {
    static constexpr double radiusM=1200,speedMps=31.3;    // 70 mph.
    Picture* to=nullptr;double eastM=0,southM=0,north=0;int64_t right=0,down=0;
    void at(double seconds,double degreesNorth) {const double turn=seconds*speedMps/radiusM;eastM=radiusM*std::cos(turn);southM=radiusM*std::sin(turn);north=degreesNorth;}
    void still() {eastM=southM=0;}
    uint32_t zooms() const override {return to->zooms();}
    const char* credit() const override {return to->credit();}
    uint32_t zoomsAt(manager::squares::Share at) const override {return to->zoomsAt(at);}
    const char* creditAt(manager::squares::Share at) const override {return to->creditAt(at);}
    void view() override {}
    const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return nullptr;}
    bool draws() const override {return true;}
    bool want(uint8_t zoom,int64_t left,int64_t top,int wide,int high) override {
        const double metres=manager::squares::metresAPixel(north,zoom);
        right=std::llround(eastM/metres);down=std::llround(southM/metres);
        return to->want(zoom,left+right,top+down,wide,high);
    }
    void draw(skateboard::Painter& p,skateboard::Rect room,skateboard::Rect strip,uint8_t zoom,int64_t left,int64_t top) const override {to->draw(p,room,strip,zoom,left+right,top+down);}
    bool came(uint32_t nowMs) override {return to->came(nowMs);}
};
static Circle circle;
#endif
// The way, the loop's alone. Made with the first recording or the first map, whichever is first: a recording begun before
// the card's maps are known, or before there is one, has its way from its beginning all the same.
static lookout::drives::DrivenWay* driven=nullptr;
static bool haveWay() {
    if(!driven)if(void* at=heap_caps_aligned_alloc(alignof(lookout::drives::DrivenWay),sizeof(lookout::drives::DrivenWay),MALLOC_CAP_SPIRAM))driven=new(at) lookout::drives::DrivenWay;
    return driven!=nullptr;
}
static void recorded(bool on) {if(haveWay()){driven->recorded(on);stale=true;}}
static void tracked(double north,double east,double metres) {if(haveWay()){driven->tracked(north,east,metres,millis());stale=true;}}
// What stands at the board's place: the flag at a finished drive's end until the board has left it, else an arrow or a dot.
static lookout::WayHeading heading;static int endSaid=-1;       // As last given to the page: a way of the arrow's, -1 the dot, -2 the flag.
static int endNow() {return driven->finished()?-2:heading.way();}
// Drawn again only for a step that shows.
static void placed(Kept& k) {
    const auto p=place::now();const uint32_t now=millis();
    if(p.fix)heading.said(now,p.speedSaid,p.speedMps,p.courseSaid,p.courseDegrees);     // With the place it came with, so one drawing has both.
    heading.step(now);
    if(endNow()!=endSaid)stale=true;
    if(!p.fix)return;
    const uint8_t zoom=k.way.mapped()?k.way.map().zoom():manager::MapTrail::followZoom;
    if(driven->placed(p.latitude,p.longitude,matchlog::recording,2*manager::squares::metresAPixel(p.latitude,zoom)))stale=true;
}
// Beside what DRIVE is told of the recording, whose clock has the page drawn once a second: the way goes in the same drawing.
static void reported(bool recording,uint32_t elapsed) {
    Kept* k=kept.load();const uint32_t now=millis();const bool ticked=elapsed!=elapsedSaid;elapsedSaid=elapsed;
    if(!k || !driven || !stale || (recording && !ticked && now-changedAt<1000))return;
    stale=false;changedAt=now;driven->drawn();k->way.changed();
    using End=manager::MapTrail::End;
    endSaid=endNow();k->way.end(endSaid==-2?End::Flag:endSaid<0?End::Dot:End::Arrow,endSaid<0?0:static_cast<unsigned>(endSaid));
}
static void handOver(Kept& k) {
    onGlass.store(false);filling.store(nullptr);
    theScreen().trackMap(&k.track,nullptr);
    k.way.cameras(nullptr);k.way.from(&driven->route,nullptr);k.way.moved(millis());     // Placed again with no map: nothing of the page points into the picture now.
    room=nullptr;roomOf.store(Handed,std::memory_order_release);
    theScreen().driveMapThere(false);
}
// What a recording not yet begun since the start will ask for: its tables stay from the first one on (setRecording()).
static size_t recordingOwed() {
    using namespace lookout;
    return (matchlog::gate?0:recordGateSlots*sizeof(skateboard::core::RecordGate::Entry))+(matchlog::recThings?0:sizeof(drives::Distinct)+drives::Distinct::slots*sizeof(uint32_t))+
           (matchlog::recTold?0:sizeof(drives::Distinct)+1024*sizeof(uint32_t));
}
static bool mapRefused=false;                              // The loop's: the last ask was, and there has been none to take its place.
// The room from the heap. Not beside a saved drive read in memory of its own: that is soon back, and to be without it now is no refusal.
static bool fromHeap() {
    static uint32_t askedAt=0;static bool refusedSaid=false;
    if(driveOwn.load() || (askedAt && millis()-askedAt<askEveryMs))return false;
    const size_t free=heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    void* at=free>=sizeof(Room)+leaveFree+recordingOwed()?heap_caps_aligned_alloc(alignof(Room),sizeof(Room),MALLOC_CAP_SPIRAM):nullptr;
    if(!at && driveOwn.load())return false;                 // One begun in between.
    askedAt=at?0:millis()|1;
    if(at || !refusedSaid)Serial.printf("MAP,room=%d,wanted=%u,owed=%u,psram_free=%u\n",at!=nullptr,static_cast<unsigned>(sizeof(Room)),static_cast<unsigned>(recordingOwed()),static_cast<unsigned>(free));
    refusedSaid=mapRefused=!at;
    if(at){roomAt=at;roomOf.store(Loops,std::memory_order_release);}
    return at!=nullptr;
}
static void ask(Kept& k) {
    if(roomHeld()?!moved(Spare,Loops):!fromHeap())return;   // Held, but not free yet: it is had in a turn or two, once the card's task has done with it.
    room=new(roomAt) Room;
    room->shown.card(k.packs[inUse].zooms(),"",&k.packs[inUse]);
    room->readers.card(k.readers[inUse]);readersCard.store(k.card[inUse]);
#ifdef LOOKOUT_MAP_DRIVE_BENCH
    circle.to=&room->shown;k.way.from(&driven->route,&circle);
#else
    k.way.from(&driven->route,&room->shown);
#endif
    k.way.cameras(&room->readers);
    filling.store(room,std::memory_order_release);
    theScreen().trackMap(&k.track,&room->shown,&room->readers);
    theScreen().driveMapThere(true);
}
// The list the cameras just ahead are told from, or none.
static void aheadList(const manager::cameras::Header* readers,uint32_t card) {
    AheadRoom* a=aheadRoom.load(std::memory_order_relaxed);
    if(!a)return;
    a->readers.card(readers?*readers:manager::cameras::Header{});aheadCard.store(card);
}
// Whether the board is about to pass a mapped plate reader or city camera, once a second. The line is counts alone, and never says where.
static void aheadStep(const Kept& k) {
    static uint32_t askedAt=0,saidAt=0,saidTold=0;static bool said=false;
    const manager::cameras::Header* list=inUse>=0 && k.readers[inUse].any?&k.readers[inUse]:nullptr;
    const auto& set=theScreen().settings();
    const lookout::ReaderAhead::Wanted wanted{list && list->cameras && set.mappedReaders(),list && list->police && set.mappedCityCams()};
    if(!(wanted.readers || wanted.cities)){theScreen().mappedReadersNoRoom(false);return;}
    const uint32_t now=millis();
    AheadRoom* a=aheadRoom.load(std::memory_order_relaxed);
    if(!a) {
        if(askedAt && now-askedAt<askEveryMs)return;
        askedAt=now|1;
        // The map goes before it: with one on the card and its room still to be taken, that much and all it leaves are left.
        const size_t free=heap_caps_get_free_size(MALLOC_CAP_SPIRAM),owed=(roomHeld() || !k.packs[inUse].count()?0:sizeof(Room))+leaveFree+recordingOwed();
        void* at=free>=sizeof(AheadRoom)+owed?heap_caps_aligned_alloc(alignof(AheadRoom),sizeof(AheadRoom),MALLOC_CAP_SPIRAM):nullptr;
        if(at || !said){said=true;Serial.printf("MAPAHEAD,room=%d,wanted=%u,psram_free=%u\n",at!=nullptr,static_cast<unsigned>(sizeof(AheadRoom)),static_cast<unsigned>(free));}
        theScreen().mappedReadersNoRoom(!at);                  // SETTINGS says it, on those switches' rows.
        if(!at)return;
        a=new(at) AheadRoom;aheadRoom.store(a,std::memory_order_release);aheadList(list,k.card[inUse]);
        saidAt=now;
    }
    const auto p=place::now();lookout::ReaderAhead::Fix fix;
    fix.good=p.fix;fix.north=p.latitude;fix.east=p.longitude;fix.ageMs=p.ageMs;fix.speedSaid=p.speedSaid;fix.mps=p.speedMps;fix.courseSaid=p.courseSaid;fix.degrees=p.courseDegrees;
    if(const auto telling=a->rule.step(now,fix,a->readers,wanted))theScreen().mappedAhead(a->rule.city(),telling==lookout::ReaderAhead::Here,a->rule.toneDue());
    if(now-saidAt<(a->rule.tellings()!=saidTold?sayEveryMs:60000u))return;
    saidAt=now;saidTold=a->rule.tellings();
    const auto& c=a->readers.counts();
    Serial.printf("MAPAHEAD,told=%lu,city=%lu,tones=%lu,city_tones=%lu,quiet=%u,whole=%d,narrow=%d,squares=%u,kept=%u,left_out=%lu,city_out=%lu,failed=%lu\n",static_cast<unsigned long>(saidTold),static_cast<unsigned long>(a->rule.cities()),
                  static_cast<unsigned long>(theScreen().mappedTones()),static_cast<unsigned long>(theScreen().mappedCityTones()),
                  static_cast<unsigned>(a->rule.quiet()),a->readers.whole(),a->rule.narrow(),static_cast<unsigned>(c.squares),static_cast<unsigned>(c.kept),static_cast<unsigned long>(c.leftOut),static_cast<unsigned long>(c.othersLeftOut),static_cast<unsigned long>(c.failures));
}
// Another card's maps, or none (-1): ABOUT, the page and the picture are told, and the last card's packs are given back.
static void use(Kept& k,int which) {
    const auto* packs=which>=0?&k.packs[which]:nullptr;
    const manager::Packs::Line* lines=nullptr;size_t count=0;
    if(which>=0)count=k.packs[which].lines(&lines);
    static const manager::cameras::Header none;            // ABOUT points into the list's words from here on: they stay where the packs' do.
    const manager::cameras::Header& readers=which>=0?static_cast<const Kept&>(k).readers[which]:none;
    count=manager::cameras::about(readers,k.readersWords,"",lines,count,k.about,std::size(k.about));
    theScreen().aboutLines(count?k.about:nullptr,count);
    k.way.holding(which>=0?k.packs[which].holding():"");
    if(room)theScreen().trackMap(&k.track,nullptr);        // Whose map it is is in the last card's words.
    if(room){room->shown.card(packs?packs->zooms():0,"",packs);room->readers.card(readers);readersCard.store(which>=0?k.card[which]:0);}
    aheadList(which>=0?&readers:nullptr,which>=0?k.card[which]:0);
    if(inUse>=0)k.whose[inUse].store(OfCard,std::memory_order_release);
    inUse=which;
    if(which>=0)k.whose[which].store(OfLoop,std::memory_order_relaxed);
    k.way.changed();
    if(room)theScreen().trackMap(&k.track,&room->shown,&room->readers);
}
// The map now shown: DRIVE's or a saved drive's.
static const manager::MapTrail& onPage(const Kept& k) {return theScreen().trackMapShown()?k.track:k.way.map();}
// Every ten seconds while the map is on the glass, in three lines half a second apart: the port keeps 256 bytes and never
// waits, so of one long line the end would be lost.
#ifdef LOOKOUT_MAP_DRIVE_BENCH
#define MAP_LINE "MAPDRIVE,"
#else
#define MAP_LINE "MAP,"
#endif
static void say(Kept& k) {
    static uint32_t saidAt=0;static bool costOwed=false,readersOwed=false;
    if(!onGlass.load()){saidAt=millis();costOwed=readersOwed=false;writeWorst=0;return;}
    lookFree();
    const auto ul=[](uint32_t v) {return static_cast<unsigned long>(v);};
    if(costOwed && millis()-saidAt>=500) {
        costOwed=false;
        const uint32_t many=timed.exchange(0),card=cardUs.exchange(0),unpack=unpackUs.exchange(0);
        Serial.printf(MAP_LINE "read=%lu,card_mean_us=%lu,card_worst_us=%lu,unpack_mean_us=%lu,unpack_worst_us=%lu,display_worst_us=%lu,psram_free=%u,internal_least=%lu,internal_low=%u,stack_left=%lu\n",
                      ul(many),ul(many?card/many:0),ul(cardWorst.exchange(0)),ul(many?unpack/many:0),ul(unpackWorst.exchange(0)),ul(writeWorst),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      ul(leastFree.exchange(UINT32_MAX)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),ul(stackLeft.load()));
        writeWorst=0;
    }
    if(readersOwed && millis()-saidAt>=1000) {
        readersOwed=false;
        const auto& c=room->readers.counts();const auto& map=onPage(k);
        Serial.printf("MAPREADERS,list=%d,whole=%d,squares=%u,kept=%u,left_out=%lu,marks=%u,marks_over=%lu,others_left_out=%lu,reads=%lu,failed=%lu,spoiled=%lu,last_us=%lu\n",room->readers.any(),room->readers.whole(),static_cast<unsigned>(c.squares),static_cast<unsigned>(c.kept),
                      ul(c.leftOut),static_cast<unsigned>(map.markCount()),ul(map.marksOver()),ul(c.othersLeftOut),ul(c.reads),ul(c.failures),ul(c.spoiled),ul(readersUs.load()));
    }
    if(millis()-saidAt<sayEveryMs)return;
    saidAt=millis();costOwed=readersOwed=true;
    using Got=picture::Got;
    const auto cells=room->shown.cells();const auto of=[&](Got got) {return static_cast<unsigned long>(room->shown.count(got));};
    Serial.printf(MAP_LINE "packs=%u,zoom=%d,squares=%lu,missing=%lu,bad=%lu,card_failed=%lu,dropped=%lu,stood_back=%lu,cells_wanted=%d,cells_there=%d,cells_plain=%d,cells_late=%d\n",static_cast<unsigned>(k.packs[inUse].count()),
                  onPage(k).mapped()?onPage(k).zoom():-1,of(Got::Good),of(Got::Missing),of(Got::Bad),of(Got::Card),of(Got::Dropped),ul(stoodBack.exchange(0)),cells.wanted,cells.there,cells.plain,cells.late);
}
#undef MAP_LINE
#ifdef LOOKOUT_MAP_DRIVE_BENCH
// Bench only: two minutes of it once there are a map, a fix and a recording (which begins by itself). The page opens by itself.
static void benchStep(Kept* k) {
    constexpr uint32_t runMs=120000;
    static uint32_t beganAt=0,saidAt=0,movedAt=0,seconds=0,late=0,lateRun=0,lateMost=0,rows=0,dropped=0,errors=0;static char last[256];
    const uint32_t now=millis();
    if(last[0]){if(now-saidAt>=sayEveryMs){saidAt=now;Serial.print(last);}return;}   // Said again and again: one could be lost.
    if(!beganAt) {
        const bool place=k && driven && driven->route.any,on=matchlog::recording && matchlog::recOwner;
        if(!room || !place || !on || theRuntime().busy()) {
            if(now-saidAt>=sayEveryMs){saidAt=now;Serial.printf("MAPDRIVE,waiting=1,card=%d,names_awaited=%d,map=%d,room=%d,fix=%d,recording=%d\n",matchlog::cardMounted.load(),namesAwaited.load(),inUse>=0,room!=nullptr,place::now().fix,on);}
            return;
        }
        beganAt=movedAt=now;rows=matchlog::recordedRows();dropped=matchlog::recOwner->droppedRecords();errors=matchlog::recOwner->errors();
        k->way.follow(true);theScreen().perform(lookout::LookoutApp::BarDrive);theRuntime().resize(board.screen());
        circle.at(0,driven->route.last.north*1e-6);stale=true;
        Serial.printf("MAPDRIVE,began=1,seconds=%lu,mph=70,nodes=%u,phone=%d\n",static_cast<unsigned long>(runMs/1000),nodes::count(),c5::BleBridge::stats().connected);
        return;
    }
    if(now-movedAt<1000)return;                            // Once a second, as the GPS says a place.
    movedAt=now;
    const bool over=now-beganAt>=runMs;
    if(room && onGlass.load()) {                           // How the last second's part of the map stands before the next is asked for.
        ++seconds;const bool missing=room->shown.cells().late!=0;
        late+=missing;lateRun=missing?lateRun+1:0;lateMost=std::max(lateMost,lateRun);
    }
    if(over)circle.still();else circle.at((now-beganAt)/1000.0,driven->route.last.north*1e-6);
    stale=true;
    if(!over && now-saidAt<sayEveryMs)return;
    saidAt=now;
    char line[sizeof last];
    std::snprintf(line,sizeof line,"MAPDRIVE,%s=1,seconds=%lu,seconds_late=%lu,late_run=%lu,recording=%d,rows=%lu,dropped=%lu,errors=%lu,queue_high=%lu,nodes=%u,phone=%d\n",over?"done":"under_way",static_cast<unsigned long>(seconds),
                  static_cast<unsigned long>(late),static_cast<unsigned long>(lateMost),matchlog::recording.load(),static_cast<unsigned long>(matchlog::recordedRows()-rows),
                  static_cast<unsigned long>(matchlog::recOwner->droppedRecords()-dropped),static_cast<unsigned long>(matchlog::recOwner->errors()-errors),
                  static_cast<unsigned long>(matchlog::recOwner->highWater()),nodes::count(),c5::BleBridge::stats().connected);
    Serial.print(line);
    if(over)std::snprintf(last,sizeof last,"%s",line);
}
#endif
// What dragging the map came to, a second after the last of it: how many drawings, in what time, and the most of the
// room's cells that were still to come at any of them. Counts alone.
static void handStep() {
    static uint32_t seen=0,beganAt=0,lastAt=0,many=0;static int lateMost=0,lateLast=0;
    const uint32_t pans=theScreen().drive().pans(),now=millis();
    if(pans!=seen && room) {
        if(!many)beganAt=now;
        many+=pans-seen;seen=pans;lastAt=now;lateLast=room->shown.cells().late;lateMost=std::max(lateMost,lateLast);
    }
    if(!many || now-lastAt<1000)return;
    Serial.printf("MAPHAND,drawings=%lu,ms=%lu,late_most=%d,late_last=%d,late_now=%d\n",static_cast<unsigned long>(many),static_cast<unsigned long>(lastAt-beganAt),lateMost,lateLast,room?room->shown.cells().late:-1);
    many=0;lateMost=lateLast=0;
}
// Every turn of the loop, before the saved drive's page is served: the room it is read in is then handed over first.
static void step() {
    if(::uploadOnly)return;
    Kept* k=kept.load(std::memory_order_acquire);
#ifdef LOOKOUT_MAP_DRIVE_BENCH
    benchStep(k);
#endif
    if(!k || !haveWay())return;
    auto& screen=theScreen();
    static bool begun=false;
    if(!begun){begun=true;k->way.from(&driven->route,nullptr);screen.driveMap(&k->way);}
    placed(*k);
    const bool in=matchlog::cardMounted.load();const uint32_t card=matchlog::cardGeneration.load();
    int next=-1;
    for(int i=0;i<2;++i)if(k->whose[i].load(std::memory_order_acquire)==Given) {
        if(in && k->card[i]==card)next=i;else k->whose[i].store(OfCard,std::memory_order_release);   // Of a card that has gone since.
    }
    if(next>=0 || (inUse>=0 && (!in || k->card[inUse]!=card)))use(*k,next);
    const bool wanted=inUse>=0 && k->packs[inUse].count() && !namesAwaited.load() && !screen.driveReading();    // With no map the picture's room is not asked for.
    if(!wanted && room)handOver(*k);
    else if(wanted && !room)ask(*k);
    if(!wanted)mapRefused=false;                           // No map on the card, or not the time for one: nothing is missing.
    screen.driveMapNoRoom(mapRefused);                     // DRIVE says it, where MAP would be. The same again changes nothing.
    onGlass.store(room && ((screen.child()==lookout::LookoutApp::Drive && screen.drive().mapShown()) || screen.trackMapShown()));
    say(*k);
    handStep();
    aheadStep(*k);
}
}
