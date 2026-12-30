// The card's small files taken through the cable (src/card_put.h, docs/CARD_OVER_USB.md), on
// the board: the port read and the card written in the card's own task, which is the one
// place that writes the card. Included by main.cpp after node_update_run.h.
//
// Nothing here is in the UI loop or a scan's task. While no file is arriving, a pass of the
// card's task looks at the port once. While one is, the pass stays here for up to `sliceMs`,
// asleep a millisecond at a time when the port has nothing, and then goes round as always:
// the other writers get their turn, and the task its 50 ms wait. The line reader, the logic
// and the 8 KB the pieces gather in are one block of external memory.
//
// The port says counts and a word (PUT lines, and a PUTLOG line when a file ends). Never a
// name, never a byte of a file. Desk-built: on no board yet.
#pragma once
#include "card_put.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

namespace cardput {
namespace put=lookout::cardput;

// A bench build that reads the port itself keeps it.
#if defined(LOOKOUT_PHONE_PACE_BENCH) || defined(LOOKOUT_FIXTURE_BLE_BENCH) || defined(LOOKOUT_DELIVERY_BENCH) || \
    defined(LOOKOUT_BATTERY_DELIVERY_BENCH) || defined(LOOKOUT_SPECTRUM_BENCH)
static void cardService() {}
static void cardGone() {}
static bool busy() {return false;}
#else
constexpr size_t bufferBytes=8192;
constexpr uint32_t sliceMs=150;              // Of each pass of the card's task while a file arrives.
constexpr uint32_t reloadAfterMs=5000;       // The makers' names are read again once the computer has been quiet this long.

struct Card final : put::Io {
    int writing=-1,reading=-1;
    static void whole(char* out,size_t room,const char* path) {std::snprintf(out,room,"/sd%s",path);}
    void letGo() {if(writing>=0)::close(writing);if(reading>=0)::close(reading);writing=reading=-1;}
    void doneReading() {if(reading>=0)::close(reading);reading=-1;}
    bool create(const char* path) override {
        letGo();
        if(!matchlog::Sink::mount())return false;
        char name[48];whole(name,sizeof name,path);
        writing=::open(name,O_WRONLY|O_CREAT|O_TRUNC,0666);
        return writing>=0;
    }
    bool write(const uint8_t* bytes,size_t count) override {
        if(writing<0 || !matchlog::cardMounted)return false;
        for(size_t done=0;done<count;) {
            const ssize_t n=::write(writing,bytes+done,count-done);
            if(n<=0)return false;
            done+=static_cast<size_t>(n);
        }
        return true;
    }
    bool close() override {
        if(writing<0)return false;
        const bool safe=::fsync(writing)==0,closed=::close(writing)==0;
        writing=-1;
        return safe && closed;
    }
    // Read from one end to the other, a buffer at a call: the file stays open between calls
    // and is closed before anything else is asked of the card.
    int read(const char* path,uint32_t offset,uint8_t* out,size_t room) override {
        if(!matchlog::cardMounted)return -1;
        if(reading<0) {
            char name[48];whole(name,sizeof name,path);
            reading=::open(name,O_RDONLY);
            if(reading<0)return -1;
        }
        if(::lseek(reading,static_cast<off_t>(offset),SEEK_SET)!=static_cast<off_t>(offset)){doneReading();return -1;}
        const ssize_t n=::read(reading,out,room);
        if(n<static_cast<ssize_t>(room))doneReading();
        return n<0?-1:static_cast<int>(n);
    }
    bool exists(const char* path) override {
        doneReading();
        char name[48];whole(name,sizeof name,path);struct stat is;
        return matchlog::cardMounted && ::stat(name,&is)==0;
    }
    bool remove(const char* path) override {
        doneReading();
        char name[48];whole(name,sizeof name,path);
        return matchlog::cardMounted && ::unlink(name)==0;
    }
    bool rename(const char* from,const char* to) override {
        doneReading();
        char was[48],is[48];whole(was,sizeof was,from);whole(is,sizeof is,to);
        return matchlog::cardMounted && ::rename(was,is)==0;
    }
    void say(const put::Answer& answer) override {
        char line[48];
        const int n=put::format(line,sizeof line,answer);
        if(n>0)Serial.write(reinterpret_cast<const uint8_t*>(line),static_cast<size_t>(n));
    }
};
struct Work {
    char line[put::lineMost];
    uint8_t buffer[bufferBytes];
    put::Lines lines{line,sizeof line};
    put::Put logic{buffer,sizeof buffer};
    Card card;
};
static Work* work=nullptr;

// Before the card is let go: no file of ours is left open on it.
static void cardGone() {if(work)work->card.letGo();}
// A file is arriving. In the card's task.
static bool busy() {return work && work->logic.active();}

// What else the handheld is doing. The makers' names being read holds their file open, and a
// file that is open cannot be given another's name: the computer asks again.
static put::Gate gate() {
    if(updateOnly)return put::Gate::Update;
    if(matchlog::recording.load() || matchlog::recClosing.load() || matchlog::trackClosing.load())return put::Gate::Recording;
    if(uploadOnly || matchlog::capture::on.load() || matchlog::capture::closing.load() || matchlog::vendorLookup::loading)return put::Gate::Busy;
    if(!matchlog::cardMounted.load() && !matchlog::Sink::mount())return put::Gate::NoCard;
    return put::Gate::Clear;
}

// The card task's side: all of it.
static void cardService() {
    static bool tried=false,namesChanged=false;
    static uint32_t heardAt=0,beganAt=0;static bool wasActive=false;
    if(!work) {
        if(tried)return;
        tried=true;
        void* at=heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM);
        if(!at){Serial.println("PUTLOG,ready=0");return;}
        work=new(at) Work;
    }
    Work& w=*work;
    const uint32_t began=millis();
    for(;;) {
        bool heard=false;
        for(unsigned budget=0;budget<600 && Serial.available();++budget) {
            const int c=Serial.read();
            if(c<0)break;
            const put::Lines::Got got=w.lines.byte(static_cast<uint8_t>(c));
            if(got==put::Lines::Got::TooLong)w.logic.tooLong(w.lines.text(),w.lines.size(),w.card);
            else if(got==put::Lines::Got::Line && put::Put::ours(w.lines.text(),w.lines.size())) {
                w.logic.line(w.lines.text(),w.lines.size(),millis(),gate(),w.card);
                heard=true;heardAt=millis();
            }
            else if(got==put::Lines::Got::Line && ::selfupdate::heard(w.lines.text(),w.lines.size())){}      // BOARD UPDATE's words (self_update_run.h).
            else if(got==put::Lines::Got::Line && paired::heard(w.lines.text(),w.lines.size()))lookout::pairing::wipe(w.line,sizeof w.line);   // The owner's key, for the loop (src/pairing.h): none of it stays here.
        }
        if(w.logic.active()) {
            if(!wasActive){wasActive=true;beganAt=millis();}
            w.logic.poll(millis(),gate(),w.card);
        }
        if(wasActive && !w.logic.active()) {
            // A file has ended, one way or the other. Counts only.
            wasActive=false;
            if(const char* name=w.logic.finished()){namesChanged=namesChanged || !std::strcmp(name,"vendors.bin");::cardholds::lookAgain();}   // ABOUT and NODE UPDATE read the card again (card_holds_run.h).
            Serial.printf("PUTLOG,done=%lu,failed=%lu,lines=%lu,refused=%lu,repeated=%lu,took_ms=%lu,psram_free=%u\n",
                          static_cast<unsigned long>(w.logic.filesDone()),static_cast<unsigned long>(w.logic.filesFailed()),
                          static_cast<unsigned long>(w.logic.linesTaken()),static_cast<unsigned long>(w.logic.linesRefused()),
                          static_cast<unsigned long>(w.logic.piecesRepeated()),static_cast<unsigned long>(millis()-beganAt),
                          static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
        }
        if(!w.logic.active() || millis()-began>=sliceMs)break;
        if(!heard)vTaskDelay(1);
    }
    // New makers' names: what is held is let go, and the card task reads the new file as it
    // does after a card has been out. Not while the computer may still be sending.
    if(namesChanged && !w.logic.active() && !matchlog::vendorLookup::loading && millis()-heardAt>=reloadAfterMs) {
        namesChanged=false;
        matchlog::vendorLookup::drop();matchlog::vendorLookup::loadTries=0;matchlog::vendorLookup::loadAt=0;
    }
}
#endif
}
