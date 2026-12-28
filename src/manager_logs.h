#pragma once
// The four diagnostic files a handheld keeps on its card, kept by a manager in the handheld's own forms and
// under its names, so that a computer's tools read a board's card as they read a handheld's
// (tools/ride_report.py):
//   Lookout/Logs/Scan journals/lookout_journal_NNN.txt   a record for each list's pass, in windows (window_journal.h)
//   Lookout/Logs/Coverage/lookout_coverage_NNN.csv       a row a pass (coverage_record.h)
//   Lookout/Logs/Nodes/lookout_nodes_NNN.csv             a line for each live node every ten seconds of a drive being kept (node_record.h)
//   Lookout/Logs/Channels/lookout_channels_NNN.csv       a line for each channel of each node's plan, as often (node_channel_record.h)
// Each is a new file at a start, the first number its folder has free, made when its first line is written.
//
// Two tasks, as on the handheld. The one that makes the passes hands lines to four queues and never waits
// (Skateboard's StorageOwner); the card's task writes them and makes them safe. A card that refuses a write
// costs a new file and not the lines; a card that is not there costs the lines the queues have no room for,
// and they are counted.
//
// What a board's rows mean where a board is not a handheld:
//   uptime_ms   the board's own clock, as its match log's, so the files line up with each other;
//   pass        the board's passes of what was handed over (manager_feed.h), one every two seconds;
//   recording   the board's own drive file is open: it follows the handheld it listens to;
//   gps_*       that handheld, as it last said; satellites used and in view are its one figure;
//   local_records, fallback_requests_total, rec_restarts_total, rec_fault_*, radar_open
//               nought: the board has no scan of its own, and none of the rest;
//   spectrum_open
//               nought, but in the build that sweeps the handheld's SPECTRUM page from bursts: there 1
//               while that page is showing, as on a handheld.
// A journal record's `heard` is what waited for the pass and what the waiting list had turned away for room
// since the pass before; a thing handed over twice between two passes is one. What a node's radio missed is
// in no figure here: unknown, never nought.
//
// No clock of its own and no radio. Counts on the cable; the files name our own nodes by their address tails
// and nothing that was heard.
#include "card_folders.h"
#include "coverage_record.h"
#include "free_number.h"
#include "manager_deal.h"
#include "manager_feed.h"
#include "manager_phone.h"
#include "node_channel_record.h"
#include "node_record.h"
#include "storage_owner.h"
#include "window_journal.h"
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
namespace lookout::manager {
// One log's file on the card, for a StorageOwner to write: <root>/Lookout/Logs/<folder>/<stem>_NNN.<extension>.
// The card's task alone calls what writes; the numbers are for anyone.
class LogFile final : public LogSink {
public:
    static constexpr std::size_t pathRoom=192;
    static constexpr int mostNumbers=1000;
    // `folder`: its place in the handheld's list of log folders (card_folders.h). `header`: a first line, or none.
    LogFile(const char* root,unsigned folder,const char* stem,const char* extension,const char* header)
        : root_(root),folder_(folders::logFolders[folder]),stem_(stem),extension_(extension),header_(header) {}
    ~LogFile() override {shut();}
    LogFile(const LogFile&)=delete;
    LogFile& operator=(const LogFile&)=delete;
    static constexpr uint32_t fullWaitMs=60000;
    // The time, for the wait after a card with no room: said by whoever is about to service this file.
    void now(uint32_t ms) {now_=ms;}
    // The first line to be written is what makes the folders and the file.
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(forgotten_)return false;                            // The owner asks for a new file, and writes again from what was last safe. No word to the card, and no refusal of the card's.
        if(file_<0 && !open())return false;
        errno=0;
        if(::write(file_,bytes,count)==static_cast<ssize_t>(count)){bytes_.fetch_add(static_cast<uint32_t>(count),std::memory_order_relaxed);held_=true;return true;}
        const int error=errno;
        if(full(error))noRoom();
        refused(1,error);
        return false;
    }
    bool sync() override {
        if(forgotten_)return false;
        errno=0;
        if(file_>=0 && fsync(file_)==0){++synced_;return true;}
        const int error=errno;
        if(error==ENOSPC || error==EFBIG)noRoom();
        refused(2,error);
        return false;
    }
    // The card went from under it: the file is forgotten as it is, never closed. The owner is refused once
    // without the card being asked anything, so that it begins a file on whatever card is in then, numbered
    // from that card's own names, and writes again what it had not yet made safe.
    void forget() {if(file_>=0)forgotten_=true;file_=-1;open_.store(false,std::memory_order_relaxed);number_.store(-1,std::memory_order_relaxed);fullSaid_=false;}
    // The last refusal since this was last asked: 0 none, else the step (3 the file could not be begun, 1 a
    // write, 2 a sync) and the system's error number. A write or a sync is said before a file not begun. The card task's.
    unsigned refusal(int& error) {const unsigned stage=stage_;error=error_;stage_=0;error_=0;return stage;}
    uint32_t synced() const {return synced_;}
    // A write or a sync was refused: this file is given up and the next number begun.
    bool restart() override {forgotten_=false;shut();return open();}
    // The file as FILES names it. False when none is open.
    bool page(char* out,std::size_t room) const {
        if(file_<0)return false;
        const int n=std::snprintf(out,room,"%s/%s/%s_%03d.%s",folders::logs,folder_,stem_,number_.load(std::memory_order_relaxed),extension_);
        return n>0 && static_cast<std::size_t>(n)<room;
    }
    bool writing(const char* page_) const {char mine[pathRoom];return page(mine,sizeof mine) && !strcasecmp(mine,page_);}
    int number() const {return open_.load(std::memory_order_relaxed)?number_.load(std::memory_order_relaxed):-1;}   // Of the file open now, or -1.
    uint32_t files() const {return files_.load(std::memory_order_relaxed);}      // Made since the start.
    uint32_t bytes() const {return bytes_.load(std::memory_order_relaxed);}      // Written, the headers not counted.
    uint32_t failed() const {return failed_.load(std::memory_order_relaxed);}    // Opens, writes and syncs the card refused.
private:
    void shut() {if(file_>=0)::close(file_);file_=-1;open_.store(false,std::memory_order_relaxed);}
    void refused(unsigned stage,int error) {failed_.fetch_add(1,std::memory_order_relaxed);if(!stage_ || (stage_==3 && stage!=3)){stage_=stage;error_=error;}}
    // No room: the card says so, a write is cut short with no error, or the file is as large as one may be.
    static bool full(int error) {return error==ENOSPC || error==EFBIG || !error;}
    // The card has no room. A file with nothing of its own in it is taken away again and its number given
    // back, so that a full card is not filled with empty names; and no file is begun for a minute.
    void noRoom() {
        fullSaid_=true;fullAt_=now_;
        if(file_<0 || held_)return;
        ::close(file_);file_=-1;open_.store(false,std::memory_order_relaxed);
        ::unlink(name_);number_.store(before_,std::memory_order_relaxed);files_.fetch_sub(1,std::memory_order_relaxed);
    }
    bool made(const char* path) const {
        struct stat facts{};
        return mkdir(path,0777)==0 || (stat(path,&facts)==0 && S_ISDIR(facts.st_mode));
    }
    bool open() {
        forgotten_=false;
        if(fullSaid_ && now_-fullAt_<fullWaitMs)return false;  // A card with no room is not asked again for a minute; it was said when it was found.
        fullSaid_=false;
        char dir[pathRoom];char* const name=name_;
        const auto under=[&](const char* page_) {const int n=std::snprintf(dir,sizeof dir,"%s%s",root_,page_);return n>0 && static_cast<std::size_t>(n)<sizeof dir && made(dir);};
        char mine[64];
        if(!folders::join(mine,sizeof mine,folders::logs,folder_) || !under(folders::home) || !under(folders::logs) || !under(mine)){refused(3,errno);return false;}
        // The numbers this log has taken, from one pass over the folder's names (free_number.h says why).
        FreeNumbers<mostNumbers> numbers(stem_,extension_);
        DIR* folder=opendir(dir);
        if(!folder){refused(3,errno);return false;}
        for(struct dirent* entry;(entry=readdir(folder));)numbers.saw(entry->d_name);
        closedir(folder);
        const int last=number_.load(std::memory_order_relaxed);
        for(int n=numbers.first(last+1);n>=0;n=numbers.first(n+1)) {
            if(std::snprintf(name,sizeof name_,"%s/%s_%03d.%s",dir,stem_,n,extension_)>=static_cast<int>(sizeof name_))break;
            const int file=::open(name,O_WRONLY|O_CREAT|O_EXCL,0666);
            if(file<0){if(errno==EEXIST)continue;break;}       // A name taken since the folder was read: the next. Anything else is the card's trouble.
            const std::size_t head=header_?std::strlen(header_):0;
            errno=0;
            if(head && ::write(file,header_,head)!=static_cast<ssize_t>(head)) {
                const int error=errno;                         // Its first line refused: the name is taken away again and its number not spent.
                ::close(file);::unlink(name);
                if(full(error)){fullSaid_=true;fullAt_=now_;}
                errno=error;break;
            }
            before_=last;number_.store(n,std::memory_order_relaxed);held_=false;
            file_=file;open_.store(true,std::memory_order_relaxed);files_.fetch_add(1,std::memory_order_relaxed);
            return true;
        }
        refused(3,errno);
        return false;
    }
    const char* root_;const char* folder_;const char* stem_;const char* extension_;const char* header_;
    int file_=-1;unsigned stage_=0;int error_=0;uint32_t synced_=0,now_=0,fullAt_=0;
    bool forgotten_=false,fullSaid_=false,held_=false;int before_=-1;   // `held_`: the file open now has bytes of the owner's in it. `before_`: the number before it.
    char name_[pathRoom+48]{};
    std::atomic<int> number_{-1};std::atomic<bool> open_{false};std::atomic<uint32_t> files_{0},bytes_{0},failed_{0};
};

class Logs {
public:
    // The queues between the two tasks. A journal record is about 120 bytes, a coverage row about 230, a
    // node's line about 130, a channel's about 45: twenty-four nodes with forty channels each, which no plan
    // gives them, are under 48 KB at once.
    static constexpr std::size_t journalRing=16*1024,coverageRing=16*1024,nodesRing=16*1024,channelsRing=64*1024;
    static constexpr std::size_t ringBytes=journalRing+coverageRing+nodesRing+channelsRing;
    static constexpr uint32_t everyMs=10000;               // Between two lines of a node, and of each of its channels.
    enum File : uint8_t {Journal,Coverage,Nodes,Channels,fileCount};
    // What only the board knows at a pass.
    struct Board {
        uint32_t now=0;
        bool nodesOn=true;                                 // Off: no node is counted live, and no node's line is written.
        bool recording=false;uint32_t recordingErrors=0,recordingDropped=0;   // The board's own drive file, and what it has cost so far.
        bool handHeard=false,fix=false,dated=false;unsigned satellites=0;     // The handheld followed.
        uint32_t internalFree=0,internalLow=0,psramFree=0,psramLow=0;
        const PhoneLink* link=nullptr;const PhoneFed* fed=nullptr;           // The phone link, where the build has one.
        bool spectrumOpen=false;                           // The handheld's SPECTRUM page is showing, where the build has it.
    };
    struct Counts {
        int file[fileCount]{-1,-1,-1,-1};uint32_t bytes[fileCount]{};      // Each file's number, -1 when none is open, and what was written to it.
        uint32_t files=0,dropped=0,errors=0,restarts=0,waiting=0;          // Of all four: files made, lines the queues had no room for, refusals, files begun again, bytes not yet safe.
        uint32_t windowsOpened=0,windowsClosed=0,passRecords=0,journalRefused=0;
        uint32_t coverageRows=0,nodeLines=0,channelLines=0;
        // The last ten seconds' lines: nodes, their channels, and of those the ones not listened on at all and
        // the ones listened on with no frame counted.
        unsigned roundNodes=0,roundChannels=0,notListened=0,noFrames=0;
    };
    // `rings`: `ringBytes` the caller keeps, in external memory on the board. `base`: a number that differs
    // from one start to the next, for the journal's windows (window_journal.h).
    Logs(const char* root,uint8_t* rings,uint32_t base,WindowJournal::Settings windows=WindowJournal::Settings{})
        : journalFile_(root,1,"lookout_journal","txt",nullptr),
          coverageFile_(root,3,"lookout_coverage","csv",CoverageRecord::header),
          nodesFile_(root,5,"lookout_nodes","csv",NodeRecord::header),
          channelsFile_(root,7,"lookout_channels","csv",NodeChannels::header),
          journalOwner_(rings,journalRing,journalFile_),
          coverageOwner_(rings+journalRing,coverageRing,coverageFile_),
          nodesOwner_(rings+journalRing+coverageRing,nodesRing,nodesFile_),
          channelsOwner_(rings+journalRing+coverageRing+nodesRing,channelsRing,channelsFile_),
          journal_(journalLine,this,windows) {journal_.base(base);}
    Logs(const Logs&)=delete;
    Logs& operator=(const Logs&)=delete;

    // --- The task that makes the passes, straight after one (Feed::step returned true). `lock(true)` and
    // `lock(false)` go round each look at the dealing, which the radio's task writes.
    template<class Lock>
    void pass(const Feed& feed,const NetworkTracker& wifi,const DeviceTracker& ble,const ProbeTracker* probers,const skateboard::core::ClientTracker* clients,
              Deal& deal,const Board& board,Lock&& lock) {
        const Feed::Counts& c=feed.counts();
        // The journal: a record for each list that took the pass, under the handheld's names for them.
        if(probers)listed("probers",*probers,c.probesNoRoom,probersSeen_,board.now);
        if(clients)listed("clients",*clients,c.clientsNoRoom,clientsSeen_,board.now);
        const bool published=listed("networks",wifi,c.networksNoRoom,wifiSeen_,board.now);
        listed("ble",ble,c.devicesNoRoom,bleSeen_,board.now);
        lock(true);const unsigned live=board.nodesOn?static_cast<unsigned>(deal.live(board.now)):0;lock(false);
        CoverageRecord row{};
        row.atMs=board.now;row.pass=c.passes;row.published=published;row.nodesOn=board.nodesOn;row.liveNodes=live;
        const auto bands=feed.passBands();row.lowRows=bands.low;row.highRows=bands.high;
        row.reportFrames=c.reports;row.nodeRows=c.networks+c.networksAgain;row.nodeNoRoom=c.networksNoRoom;
        row.recording=board.recording;row.recordingErrors=board.recordingErrors;row.recordingDropped=board.recordingDropped;
        row.spectrumOpen=board.spectrumOpen;
        row.gpsHeard=board.handHeard;row.gpsFix=board.fix;row.gpsDated=board.dated;row.gpsUsed=row.gpsInView=board.satellites;
        if(board.fed) {
            const PhoneFed& f=*board.fed;
            row.feedOverflow=f.over;row.feedOverNew=f.overNew;row.feedReplaced=f.replaced;row.feedStale=f.stale;row.feedGiven=f.given;row.feedGivenNew=f.givenNew;
            row.btFeedGiven=f.btGiven;row.btFeedOver=f.btOver;row.btFeedStale=f.btStale;row.btFeedConnectable=f.btConnectable;row.btFeedLongName=f.btLongName;row.btFeedWaiting=f.btWaiting;
        }
        if(board.link) {
            const PhoneLink& l=*board.link;
            row.phoneConnected=l.connected;row.phoneDbm=l.connected?l.signal:0;row.phoneInterval=l.connected?l.interval:0;row.phoneHeld=l.txHeld;row.phoneRetries=l.txRetries;
        }
        row.internalFree=board.internalFree;row.internalLow=board.internalLow;row.psramFree=board.psramFree;row.psramLow=board.psramLow;
        char text[CoverageRecord::lineRoom];
        if(const std::size_t size=row.format(text,sizeof text))if(coverageOwner_.append(text,size))++coverageRows_;
        // Every ten seconds of a drive being kept: each live node's line, and a line for each channel of its plan.
        // Written only while the board's own drive is being kept: left on for weeks with twenty nodes these two
        // files would be most of a card. The ten seconds go on regardless, and a round that is not written
        // still begins each node's channel counts anew, so a drive's first lines are of ten seconds at most.
        if(!board.nodesOn || (fleetBegun_ && board.now-fleetAt_<everyMs))return;
        fleetBegun_=true;fleetAt_=board.now;
        if(!board.recording) {
            for(std::size_t place=0;place<Deal::most;++place){NodeRecord node;lock(true);deal.logged(place,board.now,node,taken_);lock(false);}
            return;
        }
        roundNodes_=roundChannels_=notListened_=noFrames_=0;
        for(std::size_t place=0;place<Deal::most;++place) {
            NodeRecord node;
            lock(true);const bool use=deal.logged(place,board.now,node,taken_);lock(false);
            if(!use)continue;
            node.pass=c.passes;node.liveNodes=live;
            for(std::size_t i=0;i<taken_.count();++i) {
                const auto& one=taken_.at(i);
                if(const std::size_t size=NodeChannels::format(text,sizeof text,board.now,node.id,live,one))if(channelsOwner_.append(text,size))++channelLines_;
                ++roundChannels_;
                if(!one.listenedMs)++notListened_;else if(!one.frames)++noFrames_;
            }
            if(const std::size_t size=node.format(text,sizeof text))if(nodesOwner_.append(text,size))++nodeLines_;
            ++roundNodes_;
        }
    }
    // The same task's, for the cable.
    Counts counts() const {
        Counts c;
        const LogFile* files[fileCount]{&journalFile_,&coverageFile_,&nodesFile_,&channelsFile_};
        const StorageOwner* owners[fileCount]{&journalOwner_,&coverageOwner_,&nodesOwner_,&channelsOwner_};
        for(std::size_t i=0;i<fileCount;++i) {
            c.file[i]=files[i]->number();c.bytes[i]=files[i]->bytes();c.files+=files[i]->files();
            c.dropped+=owners[i]->droppedRecords();c.errors+=owners[i]->errors();c.restarts+=owners[i]->restarts();
            c.waiting+=static_cast<uint32_t>(owners[i]->waiting()+owners[i]->unsynced());
        }
        c.windowsOpened=journal_.opened();c.windowsClosed=journal_.closed();c.passRecords=journal_.passesWritten();c.journalRefused=journal_.refused();
        c.coverageRows=coverageRows_;c.nodeLines=nodeLines_;c.channelLines=channelLines_;
        c.roundNodes=roundNodes_;c.roundChannels=roundChannels_;c.notListened=notListened_;c.noFrames=noFrames_;
        return c;
    }

    // --- The card's task. One thing for each file and back, so that whatever else waits for the card has its turn.
    void service(uint32_t now) {for(std::size_t i=0;i<fileCount;++i)serviceOne(i,now);}
    // One of the four: true if it did anything at the card (a write, a sync, a file begun, or a refusal).
    // Then `refusalOf` says how the card took it, before the next file is sent anything.
    bool serviceOne(std::size_t file,uint32_t now) {
        LogFile* files[fileCount]{&journalFile_,&coverageFile_,&nodesFile_,&channelsFile_};
        StorageOwner* owners[fileCount]{&journalOwner_,&coverageOwner_,&nodesOwner_,&channelsOwner_};
        if(file>=fileCount)return false;
        files[file]->now(now);
        return owners[file]->service(now).did!=StorageOwner::Did::Nothing;
    }
    unsigned refusalOf(std::size_t file,int& error) {
        LogFile* files[fileCount]{&journalFile_,&coverageFile_,&nodesFile_,&channelsFile_};
        error=0;return file<fileCount?files[file]->refusal(error):0;
    }
    // Everything written and made safe. False if the card kept refusing one of them.
    bool finish(uint32_t now) {
        journalFile_.now(now);coverageFile_.now(now);nodesFile_.now(now);channelsFile_.now(now);
        bool whole=journalOwner_.finish(now);
        whole=coverageOwner_.finish(now) && whole;whole=nodesOwner_.finish(now) && whole;whole=channelsOwner_.finish(now) && whole;
        return whole;
    }
    // The card is lost: every file forgotten where the card task forgets its own. What was written and not yet
    // made safe is written again to the next card's file: each owner is refused once by its forgotten file,
    // with no word to the card and no refusal of the card's counted against it.
    void forget() {journalFile_.forget();coverageFile_.forget();nodesFile_.forget();channelsFile_.forget();}
    // The first refusal of any of the four since this was last asked, for whoever keeps the card: 0 none, 3 a
    // file that could not be begun, 1 a write, 2 a sync; and the syncs the card has taken.
    unsigned refusal(int& error) {
        unsigned first=0;error=0;
        for(LogFile* file:{&journalFile_,&coverageFile_,&nodesFile_,&channelsFile_}){int e=0;const unsigned stage=file->refusal(e);if(stage && (!first || (first==3 && stage!=3))){first=stage;error=e;}}
        return first;
    }
    uint32_t synced() const {return journalFile_.synced()+coverageFile_.synced()+nodesFile_.synced()+channelsFile_.synced();}
    // FILES: whether this is one of the four as it is being written, by the page's path.
    bool writing(const char* page) const {return journalFile_.writing(page) || coverageFile_.writing(page) || nodesFile_.writing(page) || channelsFile_.writing(page);}

private:
    struct Seen {uint32_t published=0,noRoom=0;};
    // One list's pass. A list that did not take it has no record of it, as on the handheld; what the waiting
    // list turned away meanwhile is in the record of the next pass it takes.
    template<class Tracker> bool listed(const char* source,const Tracker& tracker,uint32_t noRoomTotal,Seen& seen,uint32_t now) {
        const uint32_t published=tracker.published();
        if(published==seen.published)return false;
        seen.published=published;
        skateboard::core::PassCounts counts=tracker.lastPass();
        counts.over+=noRoomTotal-seen.noRoom;counts.heard=counts.kept+counts.over;seen.noRoom=noRoomTotal;
        journal_.pass(source,counts,now);
        return true;
    }
    static bool journalLine(void* context,const char* line,std::size_t length) {return static_cast<Logs*>(context)->journalOwner_.append(line,length);}
    LogFile journalFile_,coverageFile_,nodesFile_,channelsFile_;
    StorageOwner journalOwner_,coverageOwner_,nodesOwner_,channelsOwner_;
    WindowJournal journal_;
    NodeChannels taken_;                                   // A node's channels while their lines are written: not on a task's stack.
    Seen wifiSeen_,bleSeen_,probersSeen_,clientsSeen_;
    bool fleetBegun_=false;uint32_t fleetAt_=0,coverageRows_=0,nodeLines_=0,channelLines_=0;
    unsigned roundNodes_=0,roundChannels_=0,notListened_=0,noFrames_=0;
};
}
