#pragma once
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>

namespace lookout {
// What stopped the last failed call: a stage, the system error number if there
// was one, and the file offset. Numbers only. docs/JOURNAL.md lists the stages.
struct RecordingFault {
    enum Stage : uint8_t {None=0,Create=1,Reopen=2,ResumeSize=3,PrefixRead=4,PrefixMismatch=5,TailRead=6,
                          TailMismatch=7,Seek=8,WriteError=9,ShortWrite=10,Sync=11,Mount=12,Closed=13,SharedUnmount=14};
    uint8_t stage=None;int error=0;uint32_t offset=0;
};
// Only the card task touches this file. StorageOwner replays from the last
// successful sync. Compare any surviving tail before appending missing bytes.
//
// On reopening, the file must be the one that was being written: a replacement card can
// have the same numbered name. Reading the whole synced part back to prove it took as long
// as the file was large (seconds for a few megabytes, on the drives of 2026-11-27, with rows
// waiting all the while), so the proof is the file's two ends: its first `edge` bytes by
// their hash, and the last `edge` bytes before the sync point byte for byte, with the size
// in range. A reopening costs the same however long the recording has run.
template<auto writeBytes, auto syncFile>
class BasicRecordingFile {
    int fd_=-1;
    off_t checkpoint_=0,remaining_=0,attemptedEnd_=0;
    static constexpr uint64_t seed=14695981039346656037ULL;
    static constexpr std::size_t edge=256;
    // The file's two ends, as written so far and as they stood at the last sync.
    struct Ends {
        uint64_t headHash=seed;std::size_t headBytes=0;     // The first `edge` bytes, or all there are.
        uint8_t tail[edge]{};std::size_t tailBytes=0;       // The last `edge` bytes, or all there are.
        void add(const uint8_t* data,std::size_t n) {
            const std::size_t toHead=std::min(n,edge-headBytes);
            headHash=digest(headHash,data,toHead);headBytes+=toHead;
            if(n>=edge){std::memcpy(tail,data+n-edge,edge);tailBytes=edge;return;}
            const std::size_t keep=std::min(tailBytes,edge-n);
            std::memmove(tail,tail+tailBytes-keep,keep);std::memcpy(tail+keep,data,n);tailBytes=keep+n;
        }
    };
    Ends written_,synced_;
    RecordingFault fault_;
    bool failed(uint8_t stage,off_t offset,int error){fault_={stage,error,offset>0?static_cast<uint32_t>(offset):0};return false;}
    static uint64_t digest(uint64_t hash,const uint8_t* bytes,size_t n){
        while(n--)hash=(hash^*bytes++)*1099511628211ULL;
        return hash;
    }
public:
    bool create(const char* path) {
        errno=0;
        fd_=::open(path,O_RDWR|O_CREAT|O_EXCL,0666);
        if(fd_<0)return failed(RecordingFault::Create,0,errno);
        checkpoint_=remaining_=attemptedEnd_=0;
        written_=synced_=Ends{};
        return true;
    }
    void close() {
        if(fd_>=0)::close(fd_);
        fd_=-1;
    }
    bool resume(const char* path) {
        close();
        errno=0;
        fd_=::open(path,O_RDWR);
        if(fd_<0)return failed(RecordingFault::Reopen,0,errno);
        const off_t size=::lseek(fd_,0,SEEK_END);
        if(size<checkpoint_ || size>attemptedEnd_ || ::lseek(fd_,0,SEEK_SET)!=0){
            const int error=errno;close();return failed(RecordingFault::ResumeSize,size,error);
        }
        // A replacement card can have the same numbered filename: the two ends of the synced
        // part must be the ones this wrote, before any of its bytes are trusted.
        uint8_t buffer[edge];
        if(::read(fd_,buffer,synced_.headBytes)!=ssize_t(synced_.headBytes)){const int error=errno;close();return failed(RecordingFault::PrefixRead,0,error);}
        if(digest(seed,buffer,synced_.headBytes)!=synced_.headHash){close();return failed(RecordingFault::PrefixMismatch,checkpoint_,0);}
        const off_t tailAt=checkpoint_-static_cast<off_t>(synced_.tailBytes);
        if(::lseek(fd_,tailAt,SEEK_SET)!=tailAt || ::read(fd_,buffer,synced_.tailBytes)!=ssize_t(synced_.tailBytes)){const int error=errno;close();return failed(RecordingFault::PrefixRead,tailAt,error);}
        if(std::memcmp(buffer,synced_.tail,synced_.tailBytes)){close();return failed(RecordingFault::PrefixMismatch,checkpoint_,0);}
        written_=synced_;
        remaining_=size-checkpoint_;
        return true;
    }
    bool write(const uint8_t* data,size_t size) {
        if(fd_<0)return failed(RecordingFault::Closed,0,0);
        errno=0;
        const uint8_t* const start=data;
        const size_t count=size;
        uint8_t existing[256];
        while(size && remaining_) {
            const size_t n=std::min(size,std::min<size_t>(remaining_,sizeof existing));
            const off_t at=::lseek(fd_,0,SEEK_CUR);
            if(::read(fd_,existing,n)!=ssize_t(n))return failed(RecordingFault::TailRead,at,errno);
            if(std::memcmp(existing,data,n))return failed(RecordingFault::TailMismatch,at,0);
            data+=n;size-=n;remaining_-=n;
        }
        if(size){
            const off_t pos=::lseek(fd_,0,SEEK_CUR);
            if(pos<0)return failed(RecordingFault::Seek,0,errno);
            attemptedEnd_=std::max(attemptedEnd_,pos+static_cast<off_t>(size));
            const ssize_t wrote=writeBytes(fd_,data,size);
            if(wrote!=ssize_t(size))return failed(wrote<0?RecordingFault::WriteError:RecordingFault::ShortWrite,pos+std::max<ssize_t>(wrote,0),errno);
        }
        written_.add(start,count);
        return true;
    }
    bool sync() {
        if(fd_<0)return failed(RecordingFault::Closed,0,0);
        errno=0;
        const off_t pos=::lseek(fd_,0,SEEK_CUR);
        if(pos<0)return failed(RecordingFault::Seek,0,errno);
        if(syncFile(fd_)!=0)return failed(RecordingFault::Sync,pos,errno);
        checkpoint_=pos;synced_=written_;
        return true;
    }
    off_t syncedBytes() const {return checkpoint_;}
    bool needsHeader() const {return checkpoint_==0;}
    const RecordingFault& fault() const {return fault_;}
};
using RecordingFile=BasicRecordingFile<::write,::fsync>;
}
