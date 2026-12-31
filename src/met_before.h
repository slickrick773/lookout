#pragma once
// "Heard on earlier drives": which things were told as an alert or a warning on drives before this one, on how many of them,
// and when last. An alert's DETAILS says it, as EARLIER and LAST MET (alerts_app.h), and nothing else uses it: what is told,
// how loud and in which order are as they were.
//
// One small file on the card, "/Lookout/Met before.bin", only ever added to. A record is eight bytes: the 32-bit number
// drives::Distinct makes of an address and its radio, the drive's start in minutes since 2020, and a check of the two. No
// address, no name and no place. A record that fails its check is passed over; what a power cut left of one at the file's
// end is written over by the next. Deleting the file in FILES forgets all of it; deleting a drive or the old logs leaves it.
//
//   Drive    what the recording under way has told, until it is on the card. A recording that never knew its start's date, or
//            was at no moment leastMetres from its first place, leaves nothing.
//   Table    the file's newest records in memory, sorted, for the page to ask.
//   Keeper   the card's side of both, for either board: a little a pass, the file open only within a pass. Without a card, or
//            the memory, it goes without: the pages then say nothing of earlier drives. Where the table does not reach back to
//            the file's beginning, the page's count has a plus.
//
// The latest recording is not an earlier one: it is left out until the next begins or the board restarts.
// Two addresses in some four thousand million share a number. A device that changes its address is a new one each time.
// Pure: no card, no clock and no radio of its own. Counts only.
#include "drive_summary.h"
#include "gpx_track.h"
#include "skateboard/core/own_watch.h"
#include "time_zone.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <strings.h>
namespace lookout::met {
inline constexpr char path[]="/Lookout/Met before.bin";
inline constexpr double leastMetres=500;                       // In a straight line: a parked receiver's wander adds up along a track.
inline constexpr int64_t epoch=1577836800;                     // 2020-01-01 00:00 UTC.

// As it lies on the card, low byte first: both chips and the desk have it so in memory too.
static_assert(__BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__);
struct Record {
    uint32_t key=0,rest=0;                                     // `rest`: the minutes in its low 24 bits, the check above them.
    uint32_t minutes() const {return rest&0xFFFFFFu;}
    static uint32_t check(uint32_t key,uint32_t minutes) {
        uint32_t h=(key^0x5BD1E995u)*0x2C1B3C6Du;h^=h>>15;h=(h^minutes)*0x297A2D39u;h^=h>>13;
        return (h^h>>8^h>>16)&0xFFu;
    }
    static Record of(uint32_t key,uint32_t minutes) {return {key,(minutes&0xFFFFFFu)|check(key,minutes)<<24};}
    bool good() const {return key && minutes() && rest>>24==check(key,minutes());}
};
static_assert(sizeof(Record)==8);

// A drive's start as its summary has it ("2026-12-15 21:57", UTC), in minutes since 2020; nought when that is not known.
inline uint32_t minutesOf(const char* started) {
    clocks::Civil c{};
    if(!clocks::parse(started,c))return 0;
    const int64_t minutes=(clocks::seconds(c)-epoch)/60;
    return minutes>0 && minutes<0xFFFFFF?static_cast<uint32_t>(minutes):0;
}
// Told and never remembered. A flood's address is the network's that is attacked, and every Pwnagotchi has the same one. What the
// holder's own list told (own_watch.h): one broad name in it would fill a drive and the table, and push out cameras and trackers.
inline bool leftOut(const char* label) {
    return label && (!std::strcmp(label,"DEAUTH FLOOD") || !std::strcmp(label,"PWNAGOTCHI") || !std::strcmp(label,skateboard::core::OwnWatch::label));
}

// What the page is told: on how many earlier drives, whether only the end of the file was looked through for them, the last
// one's start, and the board's own time (nought: not known).
struct Found {unsigned drives=0;bool atLeast=false;uint32_t last=0;int64_t now=0;};
// False: it cannot be said at this moment, and what was said before stands.
using Ask=bool (*)(const uint8_t address[6],bool bluetooth,Found& found);

inline constexpr std::size_t wordRoom=16;
// "5 DRIVES", or "87+ DRIVES" where there may be more of them further back in the file.
inline const char* drivesWord(char (&out)[wordRoom],const Found& found) {
    std::snprintf(out,sizeof out,found.atLeast?"%u+ DRIVES":found.drives==1?"%u DRIVE":"%u DRIVES",found.drives);return out;
}
// "DEC 12" by the holder's own clock, with the year when it is another than this one, or when this one is not known.
inline const char* lastWord(char (&out)[wordRoom],const Found& found,uint8_t zone) {
    static constexpr const char* months[]={"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};
    const auto then=clocks::local(zone,epoch+int64_t(found.last)*60);
    const bool year=found.now<epoch || clocks::local(zone,found.now).year!=then.year;
    if(year)std::snprintf(out,sizeof out,"%s %d %d",months[(then.month-1)%12],then.day%100,then.year%10000);
    else std::snprintf(out,sizeof out,"%s %d",months[(then.month-1)%12],then.day%100);
    return out;
}

// The things the recording under way has told, each once, in a room the board gives. Not guarded: the board holds one lock
// round every call but latest().
class Drive {
public:
    static constexpr std::size_t most=896;                     // As many as the drive's own count of alerts can tell apart.
    static constexpr uint32_t everyMs=60000,waitMs=2000;       // Between two writes; and what a new recording waits, at the most, for the last one's.
    explicit Drive(uint32_t* room=nullptr) : room_(room) {}
    void room(uint32_t* to) {room_=to;}
    void began() {
        if(worth() && count_>written_)lost_+=static_cast<uint32_t>(count_-written_);
        stale_=stale_ || wrote_;
        count_=written_=0;minutes_.store(0);placed_=far_=ended_=tried_=wrote_=false;begun_=true;++turn_;
    }
    // Warnings and alerts alone. Also after the end: what the air told in the drive's last moments comes late.
    void told(const uint8_t address[6],bool bluetooth) {
        if(!room_ || !begun_)return;
        const uint32_t key=drives::Distinct::key(address,bluetooth);
        for(std::size_t i=0;i<count_;++i)if(room_[i]==key)return;
        if(count_==most){++lost_;return;}
        room_[count_++]=key;tried_=false;
    }
    // Whether known() or at() has anything new to say: asked by the task that calls them.
    bool wantsDate() const {return begun_ && !minutes_.load();}
    bool wants(double latitude,double longitude) const {
        return begun_ && !ended_ && !far_ && (!placed_ || gpx::Gate::metresApart(latitude_,longitude_,latitude,longitude)>=leastMetres);
    }
    void known(uint32_t minutes) {if(wantsDate())minutes_.store(minutes);}
    // A place of the recording's: a fix with its date, as its track takes them. The first is where it is measured from, and one far
    // enough from there is enough: a drive that comes back home still counts.
    void at(double latitude,double longitude) {
        if(!wants(latitude,longitude))return;
        if(placed_)far_=true;else {placed_=true;latitude_=latitude;longitude_=longitude;}
    }
    void ended(uint32_t nowMs) {if(begun_ && !ended_){ended_=true;tried_=false;endedMs_=nowMs;}}
    // The file was deleted: what it held of this drive goes with it, and what had not got there yet.
    void wiped() {count_=written_=0;wrote_=stale_=false;++turn_;}
    // The recording has ended and its last things have not been offered to the card: a new one waits for that, for a moment.
    bool owing(uint32_t nowMs) const {return ended_ && !tried_ && worth() && count_>written_ && nowMs-endedMs_<waitMs;}
    // Whose records are not earlier ones. From any task.
    uint32_t latest() const {return minutes_.load(std::memory_order_relaxed);}

    // The card's: what is due now, as records. Then, once they were written or refused, took().
    struct Batch {std::size_t count=0;uint32_t turn=0;};
    Batch due(Record* out,std::size_t room,uint32_t nowMs) const {
        Batch b{0,turn_};
        if(!worth() || count_==written_ || (offered_ && nowMs-offeredMs_<everyMs && !(ended_ && !tried_)))return b;
        for(;b.count<room && written_+b.count<count_;++b.count)out[b.count]=Record::of(room_[written_+b.count],minutes_.load());
        return b;
    }
    void took(const Batch& b,bool good,uint32_t nowMs) {
        offered_=true;offeredMs_=nowMs;
        if(b.turn!=turn_)return;                               // Another recording has begun, or the file is gone.
        if(good){written_+=b.count;wrote_=true;}
        tried_=!good || written_==count_;
        if(good && written_<count_)offered_=false;             // More than one piece: the next at the next pass.
    }
    // Once for each finished drive whose last things are on the card: the file is worth reading again. A next recording
    // begun at once does not lose it.
    bool finished() {
        const bool done=ended_ && wrote_ && written_==count_;
        if(!done && !stale_)return false;
        stale_=false;if(done)wrote_=false;
        return true;
    }
    uint32_t lost() const {return lost_;}                      // Told, and not remembered: no room, or never written.
private:
    bool worth() const {return minutes_.load() && far_;}
    uint32_t* room_;std::size_t count_=0,written_=0;
    std::atomic<uint32_t> minutes_{0};
    double latitude_=0,longitude_=0;                           // Its first place, once `placed_`.
    bool begun_=false,placed_=false,far_=false,ended_=false,tried_=false,wrote_=false,stale_=false,offered_=false;
    uint32_t turn_=0,endedMs_=0,offeredMs_=0,lost_=0;
};

// The newest records of the file, put in order of their key and then of their drive.
class Table {
public:
    static constexpr std::size_t least=256;                    // The most is the board's (Memory below).
    void room(Record* to,std::size_t size) {room_=to;size_=to?size:0;count_=drives_=0;}
    Record* room() const {return room_;}
    std::size_t size() const {return size_;}
    std::size_t count() const {return count_;}
    // How many drives they are of: a drive's records lie together in the file, for one is written after another.
    std::size_t drives() const {return drives_;}
    // `count` records lie in the room as they came from the file; `cut`: there are older ones, which do not.
    void take(std::size_t count,bool cut) {
        count_=drives_=0;cut_=cut;uint32_t of=0;
        for(std::size_t i=0;i<count && i<size_;++i) {
            const Record r=room_[i];
            if(!r.good())continue;
            if(r.minutes()!=of){of=r.minutes();++drives_;}
            room_[count_++]=r;
        }
        std::sort(room_,room_+count_,before);
    }
    // On how many drives but the one left out, and the last of them. A drive that wrote a thing twice is one.
    void find(uint32_t key,uint32_t leaveOut,Found& found) const {
        found.drives=0;found.atLeast=cut_;found.last=0;
        for(const Record* r=std::lower_bound(room_,room_+count_,Record{key,0},before);r<room_+count_ && r->key==key;++r) {
            if(r->minutes()==leaveOut || r->minutes()==found.last)continue;
            ++found.drives;found.last=r->minutes();
        }
    }
private:
    static bool before(const Record& a,const Record& b) {return a.key!=b.key?a.key<b.key:a.minutes()<b.minutes();}
    Record* room_=nullptr;std::size_t size_=0,count_=0,drives_=0;bool cut_=false;
};

// The card's task's part, and the page's question. What a board gives:
//   Card     open(write) -> Opened; bytes(); read(at,to,n); write(at,from,n); close() -> bool. Opened and closed within a pass.
//   Memory   most, the records its table may hold; take(records) -> Record* or null; give(Record*).
//   Lock     enter(), leave(); tryEnter() for the page's, which never waits.
enum class Opened : uint8_t {Yes,None,Failed};
template<class Card,class Memory,class Lock> class Keeper {
public:
    static constexpr std::size_t pieceRecords=2048,batch=32;   // 16 KB a read; 256 bytes a write.
    static constexpr uint32_t againMs=10000,roomAgainMs=60000;static constexpr unsigned mostTries=3;
    Keeper(Card& card,Memory& memory,Lock& driveLock,Lock& tableLock) : card_(card),memory_(memory),driveLock_(driveLock),tableLock_(tableLock) {}
    Drive drive;                                               // Under `driveLock`, but for latest().
    struct Counts {uint32_t records=0,drives=0,appended=0,refused=0,reads=0,failed=0,room=0;};
    const Counts& counts() const {return counts_;}             // The card's task's.
    uint32_t moved() const {return moved_;}                    // Moves when there is news of them.

    // One pass. `mounted` and which mount it is; `mayRead`: the card and the memory have nothing more pressing to do than the table.
    void service(bool mounted,uint32_t card,bool mayRead,uint32_t nowMs) {
        if(!mounted || card!=mount_ || !any_)cardGone();
        if(!mounted)return;
        if(!any_ || card!=mount_){any_=true;mount_=card;wanted_=true;tries_=0;waitMs_=0;}
        if(append(nowMs))return;
        {Hold hold(driveLock_);if(drive.finished()){wanted_=true;tries_=0;waitMs_=0;at_=0;}}
        if(wanted_ && mayRead && (!waitMs_ || nowMs-triedMs_>=waitMs_))read(nowMs);
    }
    // Before the card is let go, or once it has been. No file of this is ever left open on it.
    void cardGone() {if(any_ || table_.room())forget(State::None);any_=false;wanted_=false;at_=0;}
    // A file was deleted in FILES, by its path there.
    void deleted(const char* name) {
        if(strcasecmp(name,path))return;
        {Hold hold(driveLock_);drive.wiped();}
        forget(State::None);wanted_=false;at_=0;counts_.records=counts_.drives=0;++moved_;
    }
    // The page's, from the task that draws: at once, or not at all.
    bool ask(const uint8_t address[6],bool bluetooth,Found& found) {
        if(!tableLock_.tryEnter())return false;
        const State state=state_;
        found.drives=0;found.atLeast=false;found.last=0;
        if(state==State::Ready)table_.find(drives::Distinct::key(address,bluetooth),drive.latest(),found);
        tableLock_.leave();
        return state!=State::Reading;
    }
private:
    enum class State : uint8_t {None,Reading,Ready};
    struct Hold {
        explicit Hold(Lock& l) : lock(l) {lock.enter();}
        ~Hold() {lock.leave();}
        Hold(const Hold&)=delete;Hold& operator=(const Hold&)=delete;
        Lock& lock;
    };
    // The room goes back whenever there is nothing to hold in it.
    void forget(State to) {
        Record* old=nullptr;
        {Hold hold(tableLock_);old=table_.room();table_.room(nullptr,0);state_=to;}
        if(old)memory_.give(old);
    }
    // True when the card was asked for anything.
    bool append(uint32_t nowMs) {
        Record records[batch];Drive::Batch due;
        {Hold hold(driveLock_);due=drive.due(records,batch,nowMs);}
        if(!due.count)return false;
        bool good=false;
        if(card_.open(true)==Opened::Yes) {
            const uint32_t bytes=card_.bytes();
            good=card_.write(bytes-bytes%sizeof(Record),records,due.count*sizeof(Record));
            good=card_.close() && good;
        }
        if(good)counts_.appended+=static_cast<uint32_t>(due.count);else ++counts_.refused;
        ++moved_;
        Hold hold(driveLock_);drive.took(due,good,nowMs);
        return true;
    }
    void later(uint32_t nowMs,uint32_t ms) {triedMs_=nowMs;waitMs_=ms;at_=0;}
    void failed(uint32_t nowMs) {
        ++counts_.failed;++moved_;forget(State::None);
        if(++tries_>=mostTries)wanted_=false;else later(nowMs,againMs);
    }
    // The table: the room for it at the first piece, a piece a pass, and the ordering with the last.
    void read(uint32_t nowMs) {
        const Opened opened=card_.open(false);
        if(opened==Opened::Failed){failed(nowMs);return;}
        const std::size_t there=opened==Opened::Yes?card_.bytes()/sizeof(Record):0;
        if(!there) {                                           // Nothing met yet: no memory is taken for it.
            if(opened==Opened::Yes)card_.close();
            forget(State::None);wanted_=false;counts_.records=counts_.drives=counts_.room=0;++moved_;return;
        }
        if(!at_) {
            // Half of it, and half again, where there is not the memory for all: the newest are the ones kept.
            std::size_t size=std::min(there,Memory::most);
            {Hold hold(tableLock_);state_=State::Reading;}
            if(table_.size()<size) {
                forget(State::Reading);
                Record* room=nullptr;
                while(!(room=memory_.take(size)) && size/2>=Table::least)size/=2;
                if(!room){card_.close();forget(State::None);counts_.room=counts_.records=counts_.drives=0;++moved_;later(nowMs,roomAgainMs);return;}
                Hold hold(tableLock_);table_.room(room,size);
            }
            size_=size;from_=there-size;counts_.room=static_cast<uint32_t>(table_.size());
        }
        const std::size_t many=std::min(pieceRecords,size_-at_);
        const bool good=card_.read(static_cast<uint32_t>((from_+at_)*sizeof(Record)),table_.room()+at_,many*sizeof(Record));
        card_.close();++counts_.reads;
        if(!good){failed(nowMs);return;}
        at_+=many;
        if(at_<size_)return;
        table_.take(size_,from_!=0);
        counts_.records=static_cast<uint32_t>(table_.count());counts_.drives=static_cast<uint32_t>(table_.drives());++moved_;
        wanted_=false;tries_=0;at_=0;
        Hold hold(tableLock_);state_=State::Ready;
    }
    Card& card_;Memory& memory_;Lock& driveLock_;Lock& tableLock_;
    Table table_;State state_=State::None;                     // Under `tableLock`; while Reading, the card's task's alone.
    bool any_=false,wanted_=false;uint32_t mount_=0,triedMs_=0,waitMs_=0,moved_=0;unsigned tries_=0;
    std::size_t at_=0,size_=0,from_=0;Counts counts_{};
};
}
