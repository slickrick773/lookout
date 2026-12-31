// "Heard on earlier drives" on this board (src/met_before.h): its file on the card and its memory. Included by main.cpp after
// map_run.h, whose one FatFs file it opens too: both are the card's task's, and neither leaves it open from a pass to the next.
//
// Who does what. The match log's writers say what was told, under the lock they hold there for the drive's own count. The loop
// says when a recording begins, where it is and when it ends. The card's task writes, reads and puts in order, after
// the recording's writers, and holds neither lock while it does. The loop, for an alert's DETAILS, asks and never waits.
//
// Memory, all external: 4 KB from the start, and as much as the file has records for, 16 KB at the most. That is taken only
// where the map and a first recording would still have all they ask for (map_run.h), and is halved until it fits; without it
// DETAILS says nothing of earlier drives. The serial port gets counts.
#pragma once
#include "met_before.h"
namespace metbefore {
namespace met=lookout::met;
struct Card {
    met::Opened open(bool write) {
        if(!maprun::theFile() || !matchlog::cardMounted || (write && !matchlog::ensureDir(lookout::folders::home)))return met::Opened::Failed;
        const auto got=f_open(maprun::theFile(),met::path,write?FA_WRITE|FA_OPEN_ALWAYS:FA_READ);
        return got==FR_OK?met::Opened::Yes:got==FR_NO_FILE || got==FR_NO_PATH?met::Opened::None:met::Opened::Failed;
    }
    uint32_t bytes() {return static_cast<uint32_t>(f_size(maprun::theFile()));}
    bool read(uint32_t at,void* to,size_t bytes) {
        UINT got=0;
        return f_lseek(maprun::theFile(),at)==FR_OK && f_read(maprun::theFile(),to,bytes,&got)==FR_OK && got==bytes;
    }
    bool write(uint32_t at,const void* from,size_t bytes) {
        UINT put=0;
        return f_lseek(maprun::theFile(),at)==FR_OK && f_write(maprun::theFile(),from,bytes,&put)==FR_OK && put==bytes;
    }
    bool close() {return f_close(maprun::theFile())==FR_OK;}
};
struct Memory {
    static constexpr size_t most=2048;                         // 16 KB: some 43 drives of 47 things.
    met::Record* take(size_t records) {
        const size_t bytes=records*sizeof(met::Record),owed=(maprun::roomHeld()?0:sizeof(maprun::Room))+maprun::leaveFree+maprun::recordingOwed();
        return heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<bytes+owed?nullptr:static_cast<met::Record*>(heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM));
    }
    void give(met::Record* room) {heap_caps_free(room);}
};
struct Mutex {
    SemaphoreHandle_t handle;
    void enter() {xSemaphoreTake(handle,portMAX_DELAY);}
    bool tryEnter() {return xSemaphoreTake(handle,0)==pdTRUE;}
    void leave() {xSemaphoreGive(handle);}
};
struct Held {
    Card card;Memory memory;Mutex told,table;
    met::Keeper<Card,Memory,Mutex> keeper;uint32_t keys[met::Drive::most];
    explicit Held(SemaphoreHandle_t own) : told{matchlog::lock},table{own},keeper(card,memory,told,table) {keeper.drive.room(keys);}
};
static Held* held=nullptr;
// Before the card's task is made. Without the memory there is none of this, and all else goes on.
static void begin() {
    if(::uploadOnly)return;
    const SemaphoreHandle_t own=xSemaphoreCreateMutex();
    void* at=own?heap_caps_aligned_alloc(alignof(Held),sizeof(Held),MALLOC_CAP_SPIRAM):nullptr;
    if(at)held=new(at) Held(own);else if(own)vSemaphoreDelete(own);
}
// The caller holds matchlog::lock for these two.
static void told(const uint8_t address[6],bool bluetooth) {if(held)held->keeper.drive.told(address,bluetooth);}
static void began() {if(held)held->keeper.drive.began();}
// The loop's.
static void known(const char* started) {
    if(!held || !started[0] || !held->keeper.drive.wantsDate())return;
    held->told.enter();held->keeper.drive.known(met::minutesOf(started));held->told.leave();
}
// A place its track takes, by a fix with its date.
static void at(double latitude,double longitude) {
    if(!held || !held->keeper.drive.wants(latitude,longitude))return;
    held->told.enter();held->keeper.drive.at(latitude,longitude);held->told.leave();
}
static void ended() {
    if(!held)return;
    held->told.enter();held->keeper.drive.ended(millis());held->told.leave();
}
static bool owing() {
    if(!held)return false;
    held->told.enter();const bool owed=held->keeper.drive.owing(millis());held->told.leave();
    return owed;
}
static bool ask(const uint8_t address[6],bool bluetooth,met::Found& found) {
    found.now=time(nullptr);
    if(!held){found.drives=0;return true;}
    return held->keeper.ask(address,bluetooth,found);
}
// The card's task's.
static void deleted(const char* path) {if(held)held->keeper.deleted(path);}
__attribute__((noinline)) static void cardService() {
    if(!held)return;
    static uint32_t said=0,longest=0;
    const uint32_t began=millis();
    held->keeper.service(matchlog::cardMounted && !matchlog::cardLoss.lost(),matchlog::cardGeneration.load(),maprun::namesSettled() && !maprun::standBack(),began);
    longest=std::max(longest,static_cast<uint32_t>(millis()-began));
    if(held->keeper.moved()==said)return;
    said=held->keeper.moved();
    held->told.enter();const uint32_t lost=held->keeper.drive.lost();held->told.leave();
    const auto& c=held->keeper.counts();const auto ul=[](uint32_t v) {return static_cast<unsigned long>(v);};
    Serial.printf("EARLIER,records=%lu,drives=%lu,room=%lu,appended=%lu,refused=%lu,lost=%lu,reads=%lu,failed=%lu,longest_ms=%lu\n",ul(c.records),ul(c.drives),ul(c.room),
                  ul(c.appended),ul(c.refused),ul(lost),ul(c.reads),ul(c.failed),ul(longest));
}
}
