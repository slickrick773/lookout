// The card's small files taken through the cable (src/card_put.h, docs/CARD_OVER_USB.md), on the 4.3" board:
// the handheld's logic unchanged, this board's serial line and card behind it. Included by manager.cpp before
// the task that writes the card, which is the one place this runs.
//
// The board's cable is a bridge to UART0, not the chip's own USB as a handheld's is: bytes come at the line's
// speed (115,200 baud, about 11 kB a second before the text's own cost), so a node image is minutes where a
// handheld takes half a minute. Nothing is taken while a drive is recorded, nodes are updated or a saved
// drive is read for its page.
//
// The computer may ask for a faster line while its files go (`s <baud>`, src/card_put.h): the answer goes at
// the old speed and the line changes after it. Everything this board prints is at that speed until the
// computer asks for 115,200 again, or three seconds pass between files with no line of the computer's read,
// when the board goes back by itself: a computer that went away leaves the line as everything else reads it.
//
// The port says counts and a word (PUT lines, and a PUTLOG line when a file ends). Never a name, never a byte
// of a file.
#pragma once
#include "card_put.h"
#include "own_watch.h"
#include <driver/uart.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#ifdef S31_BENCH
namespace benchrun {static void cable(const char* text,size_t length);}   // Bench only (bench/bench_run.h): words no other build knows.
#endif
#if defined(S31_OTA) && defined(S31_PAGES) && defined(S31_MANAGE)
namespace otarun {static void cable(const char* text,size_t length);}     // With -DS31_OTA=1 (manager_ota_run.h): OTA,STATUS and its like.
#endif
#if defined(S31_PAGES) && defined(S31_MANAGE)
namespace paired {static bool heard(const char* text,size_t length);}     // The owner's key, for the loop (manager_paired_run.h).
#endif
#ifdef S31_PAGES
namespace ownlist {static void lookAgain();}                              // The holder's own watch names, read again (manager_ownwatch_run.h).
#endif
namespace cardput {
namespace put=lookout::cardput;
constexpr size_t bufferBytes=8192;
constexpr uint32_t sliceMs=150;              // Of each pass of the card's task while a file arrives.
constexpr uart_port_t line=UART_NUM_0;
constexpr int receiveRoom=4096;              // Lines that came while the task was elsewhere wait here.
constexpr uint32_t usualBaud=115200,revertMs=3000;
constexpr uint32_t speeds[]={115200,230400,460800,921600};
static uint32_t baudNow=usualBaud;
static std::atomic<uint32_t> speedChanges{0},speedReverts{0};
static void setSpeed(uint32_t baud) {
    std::fflush(stdout);
    uart_wait_tx_done(line,pdMS_TO_TICKS(200));           // What was said at the old speed has left.
    if(uart_set_baudrate(line,baud)==ESP_OK)baudNow=baud;
}

// Set by the loop and the card's task; read by the gate.
static std::atomic<bool> updating{false},recording{false},reading{false},active{false};
static std::atomic<uint32_t> filesDone{0},filesFailed{0};

struct Card final : put::Io {
    int writing=-1,readingFile=-1;
    static void whole(char* out,size_t room,const char* path) {std::snprintf(out,room,"/card%s",path);}
    void letGo() {if(writing>=0)::close(writing);if(readingFile>=0)::close(readingFile);writing=readingFile=-1;}
    // The card is lost (manager_mount_run.h): the files are the unmount's to free, and nothing more is sent to it.
    void forget() {writing=readingFile=-1;}
    void doneReading() {if(readingFile>=0)::close(readingFile);readingFile=-1;}
    bool create(const char* path) override {
        letGo();
        char name[48];whole(name,sizeof name,path);
        writing=::open(name,O_WRONLY|O_CREAT|O_TRUNC,0666);
        return writing>=0;
    }
    bool write(const uint8_t* bytes,size_t count) override {
        if(writing<0)return false;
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
    // Read from one end to the other, a buffer at a call: the file stays open between calls and is closed
    // before anything else is asked of the card.
    int read(const char* path,uint32_t offset,uint8_t* out,size_t room) override {
        if(readingFile<0) {
            char name[48];whole(name,sizeof name,path);
            readingFile=::open(name,O_RDONLY);
            if(readingFile<0)return -1;
        }
        if(::lseek(readingFile,static_cast<off_t>(offset),SEEK_SET)!=static_cast<off_t>(offset)){doneReading();return -1;}
        const ssize_t n=::read(readingFile,out,room);
        if(n<static_cast<ssize_t>(room))doneReading();
        return n<0?-1:static_cast<int>(n);
    }
    bool exists(const char* path) override {
        doneReading();
        char name[48];whole(name,sizeof name,path);struct stat is;
        return ::stat(name,&is)==0;
    }
    bool remove(const char* path) override {
        doneReading();
        char name[48];whole(name,sizeof name,path);
        return ::unlink(name)==0;
    }
    bool rename(const char* from,const char* to) override {
        doneReading();
        char was[48],is[48];whole(was,sizeof was,from);whole(is,sizeof is,to);
        return ::rename(was,is)==0;
    }
    bool speedOffered(uint32_t baud) override {for(const uint32_t one:speeds)if(one==baud)return true;return false;}
    void speed(uint32_t baud) override {setSpeed(baud);speedChanges.fetch_add(1,std::memory_order_relaxed);}
    void say(const put::Answer& answer) override {
        char text[48];
        const int n=put::format(text,sizeof text,answer);
        if(n>0){std::fwrite(text,1,static_cast<size_t>(n),stdout);std::fflush(stdout);}
    }
};
struct Work {
    char text[put::lineMost];
    uint8_t buffer[bufferBytes];
    put::Lines lines{text,sizeof text};
    put::Put logic{buffer,sizeof buffer};
    Card card;
};
static Work* work=nullptr;
static bool listening=false;

// Once, before the card's task starts: the serial line's bytes kept as they come, and the working memory.
static bool start() {
    if(listening)return true;
    void* at=heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM);
    if(!at)return false;
    if(uart_driver_install(line,receiveRoom,0,0,nullptr,0)!=ESP_OK){heap_caps_free(at);return false;}
    work=new(at) Work;
    listening=true;
    return true;
}

static put::Gate gate() {
    if(!cardmount::usable())return put::Gate::NoCard;      // This runs in the card's task, which owns that answer.
    if(updating.load(std::memory_order_relaxed))return put::Gate::Update;
    if(recording.load(std::memory_order_relaxed))return put::Gate::Recording;
    if(reading.load(std::memory_order_relaxed))return put::Gate::Busy;
    return put::Gate::Clear;
}

// The card task's side: all of it. While no file is arriving a pass looks at the line once; while one is, it
// stays here for up to `sliceMs` and then goes round, so the other writers get their turn.
static void service() {
    if(!listening)return;
    static uint32_t beganAt=0,heardAt=0;static bool wasActive=false;
    Work& w=*work;
    const uint32_t began=millis();
    for(;;) {
        bool heard=false;
        uint8_t in[256];
        const int have=uart_read_bytes(line,in,sizeof in,0);
        for(int i=0;i<have;++i) {
            const put::Lines::Got got=w.lines.byte(in[i]);
            if(got==put::Lines::Got::TooLong)w.logic.tooLong(w.lines.text(),w.lines.size(),w.card);
            else if(got==put::Lines::Got::Line && put::Put::ours(w.lines.text(),w.lines.size())) {
                w.logic.line(w.lines.text(),w.lines.size(),millis(),gate(),w.card);
                heard=true;heardAt=millis();
            }
#if defined(S31_PAGES) && defined(S31_MANAGE)
            else if(got==put::Lines::Got::Line && paired::heard(w.lines.text(),w.lines.size()))std::memset(w.text,0,sizeof w.text);   // None of it stays here.
#endif
#if defined(S31_BENCH) || (defined(S31_OTA) && defined(S31_PAGES) && defined(S31_MANAGE))
            else if(got==put::Lines::Got::Line) {            // Not a file's line: the board's own update's, and the bench build's words.
#ifdef S31_BENCH
                benchrun::cable(w.lines.text(),w.lines.size());
#endif
#if defined(S31_OTA) && defined(S31_PAGES) && defined(S31_MANAGE)
                otarun::cable(w.lines.text(),w.lines.size());
#endif
            }
#endif
        }
        if(w.logic.active()) {
            if(!wasActive){wasActive=true;beganAt=millis();}
            w.logic.poll(millis(),gate(),w.card);
        }
        if(wasActive && !w.logic.active()) {
            wasActive=false;
            [[maybe_unused]] const char* const name=w.logic.finished();
#ifdef S31_PAGES
            if(name && !std::strcmp(name,lookout::ownwatch::fileName))ownlist::lookAgain();
#endif
            filesDone.store(w.logic.filesDone());filesFailed.store(w.logic.filesFailed());
            std::printf("PUTLOG,done=%lu,failed=%lu,lines=%lu,refused=%lu,repeated=%lu,took_ms=%lu,baud=%lu,speed_changes=%lu,speed_reverts=%lu\n",
                        static_cast<unsigned long>(w.logic.filesDone()),static_cast<unsigned long>(w.logic.filesFailed()),
                        static_cast<unsigned long>(w.logic.linesTaken()),static_cast<unsigned long>(w.logic.linesRefused()),
                        static_cast<unsigned long>(w.logic.piecesRepeated()),static_cast<unsigned long>(millis()-beganAt),
                        static_cast<unsigned long>(baudNow),static_cast<unsigned long>(speedChanges.load()),static_cast<unsigned long>(speedReverts.load()));
        }
        // A faster line with nobody on it: back to the speed everything else reads.
        if(baudNow!=usualBaud && !w.logic.active() && millis()-heardAt>=revertMs){setSpeed(usualBaud);speedReverts.fetch_add(1,std::memory_order_relaxed);}
        active.store(w.logic.active() || baudNow!=usualBaud,std::memory_order_relaxed);   // Looked at often while the line is fast, file or no file.
        if(!w.logic.active() || millis()-began>=sliceMs)break;
        if(!heard && have<=0)vTaskDelay(1);
    }
}
}
