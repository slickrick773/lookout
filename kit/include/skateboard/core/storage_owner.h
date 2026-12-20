#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
// The one place that writes the log. Whoever produces records appends them to
// a ring buffer and never waits; a storage task takes them out in small
// chunks and hands them to a sink. A slow or pausing card then costs buffer
// space for a while, not records and not the producer's time.
//
// One task appends, one task services: that is the whole locking story. The
// ring is memory the caller supplies, PSRAM on the board.
//
// A card can refuse a write, and a file that has refused one may never take
// another. So bytes stay in the ring until a sync has made them safe, and when
// the sink refuses, the owner asks it to start a new file and writes again
// from the last sync. The files, read one after another, are then the whole
// log with nothing missing. If the old file kept some of what was written
// after its last sync, that stretch appears twice, at the join.
namespace skateboard::core {

// Where the bytes end up. A product writes a file; a test keeps them in memory.
struct LogSink {
    virtual ~LogSink()=default;
    virtual bool write(const uint8_t* bytes,std::size_t count)=0;
    virtual bool sync()=0;       // Make what was written safe against a power cut.
    // A write or a sync was refused: give up on this file and start another. False if that cannot be done yet.
    virtual bool restart()=0;
};

// A byte queue for one writer and one reader, with no lock. The capacity is
// rounded down to a power of two.
class ByteRing {
public:
    ByteRing(uint8_t* storage,std::size_t bytes) : at_(storage) {
        std::size_t size=1;while(size*2<=bytes && size*2<=(std::size_t(1)<<30))size*=2;
        mask_=static_cast<uint32_t>((storage && bytes?size:1)-1);
    }
    std::size_t capacity() const {return mask_+1u;}
    std::size_t size() const {return head_.load(std::memory_order_acquire)-tail_.load(std::memory_order_acquire);}
    // The writer: all of the record, or none of it.
    bool push(const void* bytes,std::size_t count) {
        const uint32_t head=head_.load(std::memory_order_relaxed),tail=tail_.load(std::memory_order_acquire);
        if(count>capacity()-(head-tail))return false;
        const std::size_t start=head&mask_,first=std::min(count,capacity()-start);
        std::memcpy(at_+start,bytes,first);std::memcpy(at_,static_cast<const uint8_t*>(bytes)+first,count-first);
        head_.store(head+static_cast<uint32_t>(count),std::memory_order_release);
        return true;
    }
    // The reader: copy out up to `most` of the oldest bytes, leaving them queued, then drop() what was dealt with.
    std::size_t peek(uint8_t* out,std::size_t most) const {
        const uint32_t tail=tail_.load(std::memory_order_relaxed),head=head_.load(std::memory_order_acquire);
        const std::size_t count=std::min<std::size_t>(most,head-tail),start=tail&mask_,first=std::min(count,capacity()-start);
        std::memcpy(out,at_+start,first);std::memcpy(out+first,at_,count-first);
        return count;
    }
    // The same, starting `skip` bytes in from the oldest.
    std::size_t peekAt(uint8_t* out,std::size_t skip,std::size_t most) const {
        const uint32_t tail=tail_.load(std::memory_order_relaxed),head=head_.load(std::memory_order_acquire);
        const std::size_t held=head-tail;if(skip>=held)return 0;
        const std::size_t count=std::min(most,held-skip),start=(tail+static_cast<uint32_t>(skip))&mask_,first=std::min(count,capacity()-start);
        std::memcpy(out,at_+start,first);std::memcpy(out+first,at_,count-first);
        return count;
    }
    void drop(std::size_t count) {tail_.store(tail_.load(std::memory_order_relaxed)+static_cast<uint32_t>(count),std::memory_order_release);}
private:
    uint8_t* at_;uint32_t mask_=0;
    std::atomic<uint32_t> head_{0},tail_{0};
};

class StorageOwner {
public:
    struct Settings {
        std::size_t chunk=4096;          // One write to the sink is at most this. Up to 8192.
        std::size_t flushAt=8192;        // Start writing once this much is waiting ...
        uint32_t flushEveryMs=1000;      // ... or once the oldest waiting byte is this old.
        uint32_t syncEveryMs=5000;       // Sync this long after the first unsynced write. Zero: not on a timer.
        uint32_t retryEveryMs=1000;      // While the sink cannot start a new file, ask again this often.
    };
    // Bytes stay in the ring until synced, so a sync also happens whenever half the ring is
    // written but unsynced, whatever the timer says.
    enum class Did : uint8_t {Nothing,Wrote,Synced,Restarted,Failed};
    struct Step {Did did=Did::Nothing;std::size_t bytes=0;};

    StorageOwner(uint8_t* ring,std::size_t ringBytes,LogSink& sink,Settings settings)
        : ring_(ring,ringBytes),sink_(sink),settings_(settings) {
        settings_.chunk=std::max<std::size_t>(1,std::min(settings_.chunk,chunk_.size()));
    }
    StorageOwner(uint8_t* ring,std::size_t ringBytes,LogSink& sink) : StorageOwner(ring,ringBytes,sink,Settings{}) {}
    StorageOwner(const StorageOwner&)=delete;
    StorageOwner& operator=(const StorageOwner&)=delete;

    // --- The producer's side. Never waits. With no room the record is dropped whole, and counted.
    bool append(const void* record,std::size_t count) {
        if(!ring_.push(record,count)) {
            droppedRecords_.fetch_add(1,std::memory_order_relaxed);droppedBytes_.fetch_add(static_cast<uint32_t>(count),std::memory_order_relaxed);
            return false;
        }
        appended_.fetch_add(static_cast<uint32_t>(count),std::memory_order_relaxed);
        const uint32_t held=static_cast<uint32_t>(ring_.size());
        if(held>highWater_.load(std::memory_order_relaxed))highWater_.store(held,std::memory_order_relaxed);
        return true;
    }

    // --- The storage task's side. Does one thing and returns: one chunk to the sink, or one
    // sync, or a new file after a refusal, or nothing. The caller pauses between calls so
    // other users of the card's bus get a turn.
    Step service(uint32_t nowMs) {return step(nowMs,false);}
    // Write everything that is waiting and sync, starting new files as needed. False if the
    // sink kept refusing.
    bool finish(uint32_t nowMs) {
        for(int refusals=0;;) {
            if(!restartNeeded_ && !waiting()) {
                if(!dirty_ || sync())return true;
                if(++refusals>=4)return false;
                continue;
            }
            const Did did=step(nowMs,true).did;
            if(did==Did::Synced)refusals=0;                              // Something more is safe: that is progress.
            else if(did==Did::Failed && ++refusals>=4)return false;      // Four refusals with nothing gained.
        }
    }

    // --- For whoever shows it. Bytes wrap at 4 GB; a product that logs for days should use differences.
    // Not yet written, and written but not yet synced (still held, in case the file is lost).
    std::size_t waiting() const {return ring_.size()-unsynced_.load(std::memory_order_relaxed);}
    std::size_t unsynced() const {return unsynced_.load(std::memory_order_relaxed);}
    uint32_t restarts() const {return restarts_.load(std::memory_order_relaxed);}
    std::size_t capacity() const {return ring_.capacity();}
    uint32_t highWater() const {return highWater_.load(std::memory_order_relaxed);}
    uint32_t appendedBytes() const {return appended_.load(std::memory_order_relaxed);}
    uint32_t writtenBytes() const {return written_.load(std::memory_order_relaxed);}
    uint32_t droppedRecords() const {return droppedRecords_.load(std::memory_order_relaxed);}
    uint32_t droppedBytes() const {return droppedBytes_.load(std::memory_order_relaxed);}
    uint32_t writes() const {return writes_.load(std::memory_order_relaxed);}
    uint32_t syncs() const {return syncs_.load(std::memory_order_relaxed);}
    uint32_t errors() const {return errors_.load(std::memory_order_relaxed);}

private:
    void refused() {errors_.fetch_add(1,std::memory_order_relaxed);restartNeeded_=true;restartTried_=false;}
    bool sync() {
        if(!sink_.sync()){refused();return false;}
        // Safe now: only here do the bytes leave the ring.
        ring_.drop(unsynced_.load(std::memory_order_relaxed));unsynced_.store(0,std::memory_order_relaxed);
        dirty_=false;syncs_.fetch_add(1,std::memory_order_relaxed);
        return true;
    }
    Step step(uint32_t nowMs,bool everything) {
        if(restartNeeded_) {
            // The file is no good. Ask for a new one; then everything since the last sync is written again.
            if(restartTried_ && !everything && nowMs-restartTriedMs_<settings_.retryEveryMs)return {};
            restartTried_=true;restartTriedMs_=nowMs;
            if(!sink_.restart()){errors_.fetch_add(1,std::memory_order_relaxed);return {Did::Failed,0};}
            restartNeeded_=false;unsynced_.store(0,std::memory_order_relaxed);dirty_=false;draining_=false;waitingSince_=false;
            catchingUp_=true;
            restarts_.fetch_add(1,std::memory_order_relaxed);
            return {Did::Restarted,0};
        }
        // A sync that is due comes before more writing: a backlog must not put it off.
        const std::size_t kept=unsynced_.load(std::memory_order_relaxed);
        const bool timed=settings_.syncEveryMs && nowMs-dirtySinceMs_>=settings_.syncEveryMs;
        // In a new file after a refusal, sync after every chunk until the backlog is gone: if
        // this file refuses too, the next starts from further on, so it cannot go round in circles.
        if(dirty_ && (catchingUp_ || (!everything && (timed || kept>=ring_.capacity()/2))))return sync()?Step{Did::Synced,0}:Step{Did::Failed,0};
        const std::size_t held=ring_.size()-kept;
        if(!held){waitingSince_=false;draining_=false;catchingUp_=false;return {};}
        if(!waitingSince_){waitingSince_=true;waitingSinceMs_=nowMs;}
        if(held>=settings_.flushAt)draining_=true;
        if(held<settings_.chunk)draining_=false;
        // Whole chunks while there is a backlog; the odd end only when it has waited long enough.
        const bool aged=nowMs-waitingSinceMs_>=settings_.flushEveryMs;
        const std::size_t take=draining_?settings_.chunk:(aged || everything || catchingUp_)?std::min(held,settings_.chunk):0;
        if(!take)return {};
        const std::size_t got=ring_.peekAt(chunk_.data(),kept,take);
        if(!sink_.write(chunk_.data(),got)){refused();return {Did::Failed,0};}
        unsynced_.store(kept+got,std::memory_order_relaxed);
        written_.fetch_add(static_cast<uint32_t>(got),std::memory_order_relaxed);writes_.fetch_add(1,std::memory_order_relaxed);
        if(!dirty_){dirty_=true;dirtySinceMs_=nowMs;}
        waitingSince_=ring_.size()-kept-got!=0;waitingSinceMs_=nowMs;
        return {Did::Wrote,got};
    }
    ByteRing ring_;LogSink& sink_;Settings settings_;
    std::array<uint8_t,8192> chunk_{};
    bool draining_=false,dirty_=false,waitingSince_=false,restartNeeded_=false,restartTried_=false,catchingUp_=false;
    uint32_t waitingSinceMs_=0,dirtySinceMs_=0,restartTriedMs_=0;
    std::atomic<std::size_t> unsynced_{0};
    std::atomic<uint32_t> appended_{0},written_{0},droppedRecords_{0},droppedBytes_{0},writes_{0},syncs_{0},errors_{0},highWater_{0},restarts_{0};
};
}
