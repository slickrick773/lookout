#pragma once
// CAPTURE on a manager: a file of the raw frames its own radio hears, written as the handheld writes its
// own (firmware/ws_c5_35/src/main.cpp, `matchlog::capture`). The same bytes (pcap_record.h), the same ring
// between the listener and the card (frame_ring.h), the same writer and the same start on a whole record
// after a refused write (the kit's storage owner, pcap_join.h), in the handheld's folder and under its name:
//   Lookout/Logs/Captures/lookout_capture_NNN.pcap
// so FILES and a computer find it as they find a handheld's.
//
// What is here is the handheld's `tap`, `turn`, `status` and `service`, and its REC CAPTURE rule, with the
// clock, the card and the task given by whoever runs it; the board's half is
// firmware/s31_43c_manager/main/manager_capture_run.h. Three callers, as on the handheld: the radio's task
// (tap), the pages' task (turn, recording, clockSets, status) and the card's task (service).
//
// Where it differs from the handheld, on purpose:
//  - A manager's card is never mounted again once it has gone, and nothing on a manager stands between a
//    refused write and the next file (the handheld gives the card up and mounts it again, which takes its
//    time). So a new file is asked for every five seconds at most, whoever asks and whether or not the last
//    was made, and a stop the card will not take is tried again less and less often (half a second,
//    doubling to thirty): neither an empty slot nor a card that makes files and takes no bytes is kept busy.
//  - A file given up before the card ever synced it is removed: all it held is written again in the next
//    (the writer keeps what is not synced), and a card that makes files and takes nothing is not left one
//    a try. So is a new file whose header the card would not take.
//  - The page is told NO CARD while the card's last answer to the capture was a refusal.
//  - `clockReads` counts the start, each reading that followed a setting of the clock and the reading that
//    first found real time; the handheld's also counts every look while it has none.
#include "card_folders.h"
#include "frame_ring.h"
#include "free_number.h"
#include "pcap_join.h"
#include "pcap_record.h"
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <initializer_list>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lookout::manager::capture {
inline constexpr unsigned slot=8;                              // The handheld's ninth writer: `folders::logFolders[8]`.
inline constexpr char stem[]="lookout_capture",extension[]="pcap";
inline constexpr int mostNumbers=1000;
inline constexpr std::size_t pathRoom=192;

// The folder and a file as the page names them.
inline bool folderPage(char* out,std::size_t room) {return folders::join(out,room,folders::logs,folders::logFolders[slot]);}
inline bool filePage(char* out,std::size_t room,int number) {
    char folder[64];
    if(number<0 || number>=mostNumbers || !folderPage(folder,sizeof folder))return false;
    const int n=std::snprintf(out,room,"%s/%s_%03d.%s",folder,stem,number,extension);
    return n>0 && static_cast<std::size_t>(n)<room;
}
// The first number no capture has taken on the card at `root`, its folders made when they are not there;
// -1 when there is none to be had. One pass over the folder's names, as the handheld (free_number.h).
inline int newNumber(const char* root) {
    char folder[64],path[pathRoom];
    if(!folderPage(folder,sizeof folder))return -1;
    // The folder itself last: `path` is then where the names are read.
    for(const char* each:{static_cast<const char*>(folders::home),static_cast<const char*>(folders::logs),static_cast<const char*>(folder)}) {
        struct stat facts{};
        const int n=std::snprintf(path,sizeof path,"%s%s",root,each);
        if(n<=0 || static_cast<std::size_t>(n)>=sizeof path)return -1;
        if(mkdir(path,0777)!=0 && !(stat(path,&facts)==0 && S_ISDIR(facts.st_mode)))return -1;
    }
    FreeNumbers<mostNumbers> numbers(stem,extension);
    DIR* names=opendir(path);
    if(!names)return -1;
    for(struct dirent* entry;(entry=readdir(names));)numbers.saw(entry->d_name);
    closedir(names);
    return numbers.first();
}

// Where a capture's bytes go: a file that also says which it is and whether the card will give one.
struct File : LogSink {
    virtual int number() const=0;              // The file being written or the last one written; -1 before any.
    virtual void close()=0;                    // The capture is over: the next bytes begin a new file.
    virtual bool refusing() const=0;           // The card's last answer was a refusal: of a file, a write or a sync.
    virtual uint32_t failures() const=0;       // Files, writes and syncs the card has refused.
};

// The file on a card, by the system's own calls: the board's card and a folder at the desk alike. One caller,
// the card's task, but for `number`, `writing` and `refusing`, which any task may read.
class CardFile : public File {
public:
    explicit CardFile(const char* root) {std::snprintf(root_,sizeof root_,"%s",root);pcap::fileHeader(header_);}
    ~CardFile() override {if(handle_>=0)::close(handle_);}
    // Whether the card is in and may be used, said each turn by a board whose card can be pulled or swapped
    // while it runs (manager_mount.h). Gone: an open file is the unmount's to free, so it is neither closed nor
    // removed, and nothing is sent to the card until it is back; the writer is refused and asks for a new file.
    void card(bool in) {
        if(!in && card_){handle_=-1;writing_.store(false,std::memory_order_relaxed);name_[0]=0;if(begun_)refusing_.store(true,std::memory_order_relaxed);}
        card_=in;
    }
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(!card_)return false;
        if(handle_<0 && !begun_){begun_=true;if(!open())return false;}   // A capture's first bytes are what make its file.
        if(handle_<0)return false;
        if(put(handle_,bytes,count)){refusing_.store(false,std::memory_order_relaxed);return true;}
        writeFailed_.fetch_add(1,std::memory_order_relaxed);refusing_.store(true,std::memory_order_relaxed);return false;
    }
    bool sync() override {
        if(!card_)return false;
        if(handle_>=0 && fsync(handle_)==0){safe_=true;refusing_.store(false,std::memory_order_relaxed);return true;}
        if(handle_>=0){writeFailed_.fetch_add(1,std::memory_order_relaxed);refusing_.store(true,std::memory_order_relaxed);}
        return false;
    }
    // Given up on: if the card never synced it, all it held is still the writer's to write again, and it is removed.
    bool restart() override {
        if(!card_)return false;
        letGo();
        if(name_[0] && !safe_){unlink(name_);removed_.fetch_add(1,std::memory_order_relaxed);}
        name_[0]=0;begun_=true;
        return open();
    }
    void close() override {letGo();name_[0]=0;begun_=false;}
    int number() const override {return number_.load(std::memory_order_relaxed);}
    bool refusing() const override {return refusing_.load(std::memory_order_relaxed);}
    uint32_t failures() const override {return refused()+writeFailed();}
    bool writing() const {return writing_.load(std::memory_order_relaxed);}             // A file is open now.
    uint32_t files() const {return files_.load(std::memory_order_relaxed);}             // Files made.
    uint32_t refused() const {return refused_.load(std::memory_order_relaxed);}         // Times a file could not be made.
    uint32_t writeFailed() const {return writeFailed_.load(std::memory_order_relaxed);} // Writes and syncs the card refused.
    uint32_t removed() const {return removed_.load(std::memory_order_relaxed);}         // Files removed: never synced, or with no header.
protected:
    // All of `count`, or false. A test refuses here what a full card would.
    virtual bool put(int handle,const uint8_t* bytes,std::size_t count) {
        for(std::size_t done=0;done<count;) {
            const ssize_t n=::write(handle,bytes+done,count-done);
            if(n<=0)return false;
            done+=static_cast<std::size_t>(n);
        }
        return true;
    }
private:
    void letGo() {if(handle_>=0)::close(handle_);handle_=-1;writing_.store(false,std::memory_order_relaxed);}
    bool open() {
        char page[pathRoom],name[pathRoom+64];
        const int n=newNumber(root_);
        const int made=n>=0 && filePage(page,sizeof page,n) && std::snprintf(name,sizeof name,"%s%s",root_,page)<static_cast<int>(sizeof name)
                       ?::open(name,O_WRONLY|O_CREAT|O_EXCL,0666):-1;
        if(made<0){refusing_.store(true,std::memory_order_relaxed);refused_.fetch_add(1,std::memory_order_relaxed);return false;}
        if(!put(made,header_,sizeof header_)) {
            // Made, and it would not take its header: removed, or a full card gains an empty file at every try.
            ::close(made);unlink(name);removed_.fetch_add(1,std::memory_order_relaxed);
            refusing_.store(true,std::memory_order_relaxed);refused_.fetch_add(1,std::memory_order_relaxed);return false;
        }
        handle_=made;number_.store(n,std::memory_order_relaxed);writing_.store(true,std::memory_order_relaxed);
        refusing_.store(false,std::memory_order_relaxed);files_.fetch_add(1,std::memory_order_relaxed);
        std::snprintf(name_,sizeof name_,"%s",name);safe_=false;
        return true;
    }
    char root_[64]{},name_[pathRoom+64]{};uint8_t header_[pcap::fileHeaderBytes]{};
    int handle_=-1;bool begun_=false,safe_=false,card_=true;
    std::atomic<int> number_{-1};std::atomic<bool> writing_{false},refusing_{false};
    std::atomic<uint32_t> files_{0},refused_{0},writeFailed_{0},removed_{0};
};

// For FILES, in the card's task: whether the page's `path` is the capture being written now.
inline bool writingNow(const CardFile& file,const char* path) {
    char mine[pathRoom];
    return file.writing() && filePage(mine,sizeof mine,file.number()) && !strcasecmp(mine,path);
}

// What the CAPTURE page is told (ReconApp::CaptureStatus, field for field).
struct Status {bool running=false;uint32_t frames=0,lost=0,bytes=0,seconds=0;uint8_t channel=0;int file=-1;bool card=false;};
// The page's own record of it, filled from that: one place for the board and for the desk's test of the page.
template<class Shown> Shown shown(const Status& s) {
    Shown c;
    c.running=s.running;c.frames=s.frames;c.lost=s.lost;c.bytes=s.bytes;c.seconds=s.seconds;c.channel=s.channel;c.file=s.file;c.card=s.card;
    return c;
}
// For the cable: counts only.
struct Counts {
    bool running=false,closing=false,dated=false;int file=-1;
    uint32_t captures=0,withRecording=0;       // Captures begun since a start, and how many of them REC CAPTURE began.
    uint32_t frames=0;                         // Frames taken into this capture.
    uint32_t noRoom=0;                         // Frames let go for want of room between the listener and the card.
    uint32_t linkLeftOut=0;                    // The node link's own frames to this board, left out.
    uint32_t bytes=0,written=0;                // Bytes handed to the card's writer, and bytes its files have taken (a stretch written again counts twice).
    uint32_t writeFailures=0;                  // Writes, syncs and new files the card refused, in this capture.
    uint32_t clockReads=0;                     // See the top of this file.
    uint32_t filesJoined=0;                    // Files begun on the start of a record put back (pcap_join.h).
    uint32_t waiting=0;                        // Bytes between the listener and the card now.
    uint32_t stopTries=0;                      // Stops the card would not take, since a start.
};

class Run {
public:
    // The handheld's sizes: 256 KB between the listener and the card's task, 128 KB queued for the card.
    static constexpr std::size_t frameRingBytes=256*1024,queueBytes=128*1024;
    static constexpr uint32_t newFileEveryMs=5000,stopFirstMs=500,stopMostMs=30000;
    enum class Did : uint8_t {Nothing,Started,Stopped};

    Run(uint8_t* frameRoom,std::size_t frameBytes,uint8_t* queueRoom,std::size_t queueRoomBytes,File& file)
        : ring_(frameRoom,frameBytes),file_(file),paced_(file),joined_(paced_),owner_(queueRoom,queueRoomBytes,joined_,settings()) {}
    // This board's own address, before the first capture: the link's frames to it are left out.
    void own(const uint8_t address[6]) {std::memcpy(own_,address,6);}

    // --- The radio's task. One frame as the kit hands it over: without its four check bytes. `timerUs` is
    // the board's own count of microseconds, the one `service` is given.
    void tap(const uint8_t* frame,std::size_t length,int8_t signal,uint8_t channel,int64_t timerUs) {
        if(!on_.load(std::memory_order_relaxed))return;
        if(pcap::ourLink(frame,length,own_)){ours_.fetch_add(1,std::memory_order_relaxed);return;}
        const std::size_t need=pcap::recordBytes(length+4);
        uint8_t* at=ring_.reserve(need);
        if(!at){lost_.fetch_add(1,std::memory_order_relaxed);return;}
        pcap::record(at,need,static_cast<uint64_t>(timerUs+offsetUs_.load(std::memory_order_relaxed)),frame,length+4,channel,signal);
        ring_.commit(need);
        frames_.fetch_add(1,std::memory_order_relaxed);channel_.store(channel,std::memory_order_relaxed);
    }

    // --- The pages' task.
    void turn(bool start) {wanted_.store(start);}
    bool wanted() const {return wanted_.load();}
    bool on() const {return on_.load(std::memory_order_relaxed);}            // Frames are being taken.
    bool closing() const {return closing_.load(std::memory_order_relaxed);}  // Stopped, and not all of it on the card yet.
    // REC CAPTURE, every turn of the loop: a capture starts with each recording and stops with it. One
    // started by hand is left alone, and so is one already running when a recording starts.
    void recording(bool now,bool withRec) {
        if(now && !recWas_ && withRec && !wanted_.load()){turn(true);byRec_=true;withRec_.fetch_add(1,std::memory_order_relaxed);}
        if(!now && recWas_ && byRec_){turn(false);byRec_=false;}
        recWas_=now;
    }
    // How many times the board's clock has been set: a running capture reads the clock again when it changes.
    void clockSets(uint32_t sets) {clockSets_.store(sets,std::memory_order_relaxed);}
    Status status(uint32_t nowMs,bool card) const {
        Status s;
        s.running=on_.load();s.frames=frames_.load();s.lost=lost_.load();s.bytes=bytes_.load();s.channel=channel_.load();s.file=shownFile_.load();
        s.card=card && !file_.refusing();
        s.seconds=s.running?(nowMs-beganMs_.load())/1000:stoppedSeconds_.load();
        return s;
    }

    // --- The card's task: start and stop as asked, and move what the listener gathered to the card.
    // `wallUs` is the board's clock, since 1970, read with `timerUs`.
    Did service(uint32_t nowMs,int64_t timerUs,int64_t wallUs,bool card) {
        Did did=Did::Nothing;
        paced_.now(nowMs);
        if(wanted_.load() && !on_.load() && !closing_.load() && card) {
            ring_.clear();frames_=0;lost_=0;bytes_=0;channel_=0;ours_=0;clockReads_=0;shownFile_=-1;
            joined_.clear();
            writtenBase_.store(owner_.writtenBytes());failuresBase_.store(file_.failures());joinsBase_.store(joined_.joins());
            beganUs_=timerUs;beganMs_.store(nowMs);stamp(timerUs,wallUs);clockReads_.fetch_add(1,std::memory_order_relaxed);
            captures_.fetch_add(1,std::memory_order_relaxed);
            on_.store(true);did=Did::Started;
        }
        if(!wanted_.load() && on_.load()){on_.store(false);closing_.store(true);stoppedSeconds_.store((nowMs-beganMs_.load())/1000);stopWaitMs_=stopFirstMs;stopTriedMs_=nowMs-stopFirstMs;}
        // The clock was set after the start, or set again: real time from here on.
        if(on_.load()) {
            const uint32_t sets=clockSets_.load(std::memory_order_relaxed);
            if(pcap::wantsStamp(dated_.load(std::memory_order_relaxed),sets,stampedSets_)) {
                const bool was=dated_.load(std::memory_order_relaxed),set=sets!=stampedSets_;
                stamp(timerUs,wallUs);
                if(set || (!was && dated_.load(std::memory_order_relaxed)))clockReads_.fetch_add(1,std::memory_order_relaxed);
            }
        }
        // From the listener's ring to the card's queue, then to the card: at most 64 KB a call, so that
        // whoever else writes the card gets a turn between calls.
        for(int chunks=0;chunks<16;++chunks) {
            for(int pieces=0;pieces<64;++pieces) {
                std::size_t ready=0;const uint8_t* at=ring_.peek(ready);
                if(!at || !ready)break;
                const std::size_t piece=ready<4096?ready:4096;
                if(owner_.capacity()-owner_.waiting()-owner_.unsynced()<piece)break;   // The card's queue is full: the rest waits in the ring.
                if(!owner_.append(at,piece))break;
                ring_.release(piece);bytes_.fetch_add(static_cast<uint32_t>(piece),std::memory_order_relaxed);
            }
            const auto step=owner_.service(nowMs).did;
            showFile();
            if(step==StorageOwner::Did::Nothing || step==StorageOwner::Did::Failed)break;
        }
        if(closing_.load() && !ring_.used() && nowMs-stopTriedMs_>=stopWaitMs_) {
            stopTriedMs_=nowMs;
            if(owner_.finish(nowMs)) {
                showFile();
                file_.close();closing_.store(false);did=Did::Stopped;
            } else {
                stopTries_.fetch_add(1,std::memory_order_relaxed);
                stopWaitMs_=stopWaitMs_*2>stopMostMs?stopMostMs:stopWaitMs_*2;
            }
        }
        return did;
    }
    Counts counts() const {
        Counts c;
        c.running=on_.load();c.closing=closing_.load();c.dated=dated_.load();c.file=shownFile_.load();
        c.captures=captures_.load();c.withRecording=withRec_.load();
        c.frames=frames_.load();c.noRoom=lost_.load();c.linkLeftOut=ours_.load();c.bytes=bytes_.load();c.written=owner_.writtenBytes()-writtenBase_.load();
        c.writeFailures=file_.failures()-failuresBase_.load();c.clockReads=clockReads_.load();c.filesJoined=joined_.joins()-joinsBase_.load();
        c.waiting=static_cast<uint32_t>(ring_.used()+owner_.waiting()+owner_.unsynced());c.stopTries=stopTries_.load();
        return c;
    }
private:
    static StorageOwner::Settings settings() {StorageOwner::Settings s;s.retryEveryMs=newFileEveryMs;return s;}
    // The 1970 time is taken from the board's clock; until it has one, the time since the capture began.
    // The count of settings is read first: a setting that lands in between is seen at the next service.
    void stamp(int64_t timerUs,int64_t wallUs) {
        stampedSets_=clockSets_.load(std::memory_order_relaxed);
        offsetUs_.store(pcap::timeOffset(wallUs,timerUs,beganUs_),std::memory_order_relaxed);
        dated_.store(wallUs>=pcap::datedAfterUs,std::memory_order_relaxed);
    }
    // Between the writer and the file: a new file no more often than every `newFileEveryMs`. The writer
    // spaces out only the files that could not be made; one that was made and then took nothing it asks
    // to replace at once, and would again, as fast as it is served.
    class Paced final : public LogSink {
    public:
        explicit Paced(File& file) : file_(file) {}
        bool write(const uint8_t* bytes,std::size_t count) override {return file_.write(bytes,count);}
        bool sync() override {return file_.sync();}
        bool restart() override {
            if(asked_ && now_-askedMs_<newFileEveryMs)return false;
            asked_=true;askedMs_=now_;
            return file_.restart();
        }
        void now(uint32_t ms) {now_=ms;}
    private:
        File& file_;uint32_t now_=0,askedMs_=0;bool asked_=false;
    };
    // The page's FILE is this capture's own: none until the card has taken something of it.
    void showFile() {if(file_.number()>=0 && owner_.writtenBytes()!=writtenBase_.load())shownFile_.store(file_.number());}
    FrameRing ring_;File& file_;Paced paced_;pcap::JoinedSink joined_;StorageOwner owner_;
    uint8_t own_[6]{};
    std::atomic<bool> on_{false},wanted_{false},closing_{false},dated_{false};
    std::atomic<uint32_t> frames_{0},lost_{0},bytes_{0},ours_{0},clockReads_{0},clockSets_{0},captures_{0},withRec_{0},stopTries_{0};
    std::atomic<uint32_t> beganMs_{0},stoppedSeconds_{0},writtenBase_{0},failuresBase_{0},joinsBase_{0};
    std::atomic<uint8_t> channel_{0};std::atomic<int> shownFile_{-1};std::atomic<int64_t> offsetUs_{0};
    int64_t beganUs_=0;uint32_t stampedSets_=0,stopWaitMs_=stopFirstMs,stopTriedMs_=0;
    bool recWas_=false,byRec_=false;                           // The pages' task only.
};
}
