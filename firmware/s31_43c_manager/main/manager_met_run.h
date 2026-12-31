// "Heard on earlier drives" on the 4.3" board (src/met_before.h): its file on the card and its memory, as the handheld's
// firmware/ws_c5_35/src/met_before_run.h. Included by manager.cpp before the task that writes the card, after
// manager_mount_run.h.
//
// All of it is the card's task's but ask(), which the loop calls for an alert's DETAILS and which never waits. The file is
// open only within a turn of that task, and as the card's watch numbers the writers this is the sixth. A drive the card went
// from under, and that goes on once a card is back, is one drive here, with what was told and where it was in between. The
// memory is external. Counts only on the cable.
#pragma once
#include "manager_tally.h"
#include "met_before.h"
#include <esp_heap_caps.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <sys/stat.h>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <new>
#include <unistd.h>

namespace metbefore {
namespace met=lookout::met;
static constexpr unsigned writer=6;
struct Card {
    int file=-1;bool writing=false;
    met::Opened open(bool write) {
        if(!cardmount::usable())return met::Opened::Failed;
        char name[64];std::snprintf(name,sizeof name,"%s%s",cardmount::root,met::path);
        errno=0;writing=write;file=::open(name,write?O_RDWR|O_CREAT:O_RDONLY,0666);
        if(file>=0)return met::Opened::Yes;
        if(!write && errno==ENOENT)return met::Opened::None;
        if(write)cardmount::notBegun(writer);
        return met::Opened::Failed;
    }
    uint32_t bytes() {struct stat s{};return fstat(file,&s)==0 && s.st_size>0?static_cast<uint32_t>(s.st_size):0;}
    bool read(uint32_t at,void* to,size_t bytes) {return lseek(file,at,SEEK_SET)==static_cast<off_t>(at) && ::read(file,to,bytes)==static_cast<ssize_t>(bytes);}
    bool write(uint32_t at,const void* from,size_t bytes) {
        errno=0;
        if(lseek(file,at,SEEK_SET)==static_cast<off_t>(at) && ::write(file,from,bytes)==static_cast<ssize_t>(bytes))return true;
        cardmount::refused(writer,1,errno);return false;
    }
    bool close() {
        errno=0;const bool ok=::close(file)==0;file=-1;
        if(writing && !ok)cardmount::refused(writer,2,errno);
        return ok;
    }
};
struct Memory {
    static constexpr size_t most=4096;                         // 32 KB: some 87 drives of 47 things.
    met::Record* take(size_t records) {return static_cast<met::Record*>(heap_caps_malloc(records*sizeof(met::Record),MALLOC_CAP_SPIRAM));}
    void give(met::Record* room) {heap_caps_free(room);}
};
struct Mutex {
    StaticSemaphore_t room;SemaphoreHandle_t handle=xSemaphoreCreateMutexStatic(&room);
    void enter() {xSemaphoreTake(handle,portMAX_DELAY);}
    bool tryEnter() {return xSemaphoreTake(handle,0)==pdTRUE;}
    void leave() {xSemaphoreGive(handle);}
};
struct Held {
    Card card;Memory memory;Mutex told,table;met::Keeper<Card,Memory,Mutex> keeper{card,memory,told,table};
    uint32_t keys[met::Drive::most];
    Held() {keeper.drive.room(keys);}
};
static std::atomic<Held*> held{nullptr};
struct Shown {met::Keeper<Card,Memory,Mutex>::Counts counts;uint32_t lost=0,longestMs=0;};
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;static Shown shown;       // Around `shown`, for the cable's line.

// The card's task's, at its start. Without the memory there is none of this, and all else goes on.
static void begin() {
    void* at=heap_caps_aligned_alloc(alignof(Held),sizeof(Held),MALLOC_CAP_SPIRAM);
    if(at)held.store(new(at) Held);
}
static void began() {if(Held* h=held.load())h->keeper.drive.began();}
// The first time a handheld says is the drive's start.
static void known(const skateboard::core::wigle::Stamp& at) {
    Held* h=held.load();
    if(!h || !h->keeper.drive.wantsDate())return;
    char started[17];
    std::snprintf(started,sizeof started,"%04u-%02u-%02u %02u:%02u",unsigned(at.year)%10000,unsigned(at.month)%100,unsigned(at.day)%100,unsigned(at.hour)%100,unsigned(at.minute)%100);
    h->keeper.drive.known(met::minutesOf(started));
}
// A place the handheld listened to said, when it is one its track takes: a fix with the time. Also while no card is in.
static void at(const skateboard::core::nodelink::PositionNow& p) {
    namespace nl=skateboard::core::nodelink;
    Held* h=held.load();
    if(h && (p.marks&(nl::HasFix|nl::HasTime))==(nl::HasFix|nl::HasTime))h->keeper.drive.at(nl::degreesOf(p.latitudeE7),nl::degreesOf(p.longitudeE7));
}
// A line of the match log, told in a drive.
static void told(const char* text,size_t length) {
    Held* h=held.load();uint8_t address[6];bool bluetooth=false;char list[lookout::manager::Tally::listRoom];
    if(h && lookout::manager::Tally::told(text,length,address,bluetooth,list) && !met::leftOut(list))h->keeper.drive.told(address,bluetooth);
}
static void ended(uint32_t now) {if(Held* h=held.load())h->keeper.drive.ended(now);}
static void deleted(const char* page) {if(Held* h=held.load())h->keeper.deleted(page);}
static void cardGone() {if(Held* h=held.load())h->keeper.cardGone();}
// Every turn. `mayRead`: no drive is being read for its page and no file comes through the cable.
static void cardService(uint32_t now,bool mayRead) {
    Held* h=held.load();
    if(!h)return;
    const auto began=millis();const uint32_t wrote=h->keeper.counts().appended;
    // A finished drive's last things all go now: the next may begin at the next turn.
    unsigned pieces=0;
    do h->keeper.service(cardmount::usable(),cardmount::gate.generation(),mayRead,now);
    while(h->keeper.drive.owing(now) && cardmount::usable() && ++pieces<=met::Drive::most/32);
    if(h->keeper.counts().appended!=wrote && cardmount::usable())cardmount::took(writer,now);
    const uint32_t took=static_cast<uint32_t>(millis()-began);
    portENTER_CRITICAL(&guard);shown.counts=h->keeper.counts();shown.lost=h->keeper.drive.lost();if(took>shown.longestMs)shown.longestMs=took;portEXIT_CRITICAL(&guard);
}
// The loop's, for the page.
[[maybe_unused]] static bool ask(const uint8_t address[6],bool bluetooth,met::Found& found) {
    found.now=time(nullptr);Held* h=held.load();
    if(!h){found.drives=0;return true;}
    return h->keeper.ask(address,bluetooth,found);
}
static void line() {
    portENTER_CRITICAL(&guard);const Shown s=shown;portEXIT_CRITICAL(&guard);
    const auto& c=s.counts;const auto ul=[](uint32_t v) {return static_cast<unsigned long>(v);};
    std::printf("S31EARLIER,records=%lu,drives=%lu,room=%lu,appended=%lu,refused=%lu,lost=%lu,reads=%lu,failed=%lu,longest_ms=%lu\n",ul(c.records),ul(c.drives),ul(c.room),
                ul(c.appended),ul(c.refused),ul(s.lost),ul(c.reads),ul(c.failed),ul(s.longestMs));
}
} // namespace metbefore
