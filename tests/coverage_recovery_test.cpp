// Inject faults at the filesystem boundary so RecordingFile itself must detect them.
#include "coverage_record.h"
#include "storage_owner.h"
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>
#include "recording_file.h"

namespace {
enum class Fault { None, ShortWrite, WriteError, SyncError };
Fault fault=Fault::None;

ssize_t coverageWrite(int fd,const void* bytes,size_t size){
    if(fault==Fault::ShortWrite){fault=Fault::None;return ::write(fd,bytes,size/2);}
    if(fault==Fault::WriteError){fault=Fault::None;errno=EIO;return -1;}
    return ::write(fd,bytes,size);
}
int coverageSync(int fd){
    if(fault==Fault::SyncError){fault=Fault::None;errno=EIO;return -1;}
    return ::fsync(fd);
}
}

using namespace lookout;
namespace {
struct CoverageCard : LogSink {
    BasicRecordingFile<coverageWrite,coverageSync> file;
    const char* path;
    explicit CoverageCard(const char* path):path(path){}
    bool write(const uint8_t* p,size_t n) override{return file.write(p,n);}
    bool sync() override{return file.sync();}
    bool restart() override{return file.resume(path);}
};
void check(Fault interruption){
    char dir[]="/tmp/coverage-test-XXXXXX";
    assert(mkdtemp(dir));
    const std::string path=std::string(dir)+"/coverage.csv", removed=path+".removed";
    CoverageCard card(path.c_str());
    std::string expected=CoverageRecord::header;
    assert(card.file.create(card.path));
    assert(card.write(reinterpret_cast<const uint8_t*>(expected.data()),expected.size()));
    assert(card.sync());

    uint8_t ring[8192];
    StorageOwner::Settings cfg;cfg.chunk=64;cfg.flushAt=1;cfg.flushEveryMs=1;cfg.retryEveryMs=1;
    StorageOwner owner(ring,sizeof ring,card,cfg);
    auto samples=[&](unsigned first,unsigned end){
        for(unsigned pass=first;pass<=end;++pass){
            CoverageRecord sample{pass*1000,pass,true,true,3,1,8,9,pass,pass*3,0,0,0,pass<60,0,0,0};
            char line[CoverageRecord::lineRoom];auto len=sample.format(line,sizeof line);
            assert(len && owner.append(line,len));expected.append(line,len);
        }
    };
    samples(1,20);assert(owner.finish(1));
    const auto checkpoint=card.file.syncedBytes();
    samples(21,40);fault=interruption;
    for(unsigned now=2;now<100 && !owner.errors();++now)owner.service(now);
    if(!owner.errors())owner.service(10000); // Trigger the normal periodic sync.
    assert(owner.errors()==1 && fault==Fault::None && card.file.syncedBytes()==checkpoint);
    // The file says which step refused, with the error number when the system gave one.
    const RecordingFault first=card.file.fault();
    if(interruption==Fault::ShortWrite)assert(first.stage==RecordingFault::ShortWrite && first.error==0 && first.offset>static_cast<uint32_t>(checkpoint));
    if(interruption==Fault::WriteError)assert(first.stage==RecordingFault::WriteError && first.error==EIO && first.offset>=static_cast<uint32_t>(checkpoint));
    if(interruption==Fault::SyncError)assert(first.stage==RecordingFault::Sync && first.error==EIO && first.offset>static_cast<uint32_t>(checkpoint));
    card.file.close();assert(::rename(path.c_str(),removed.c_str())==0);
    samples(41,60);owner.service(11000);assert(owner.errors()==2 && owner.restarts()==0);
    assert(card.file.fault().stage==RecordingFault::Reopen && card.file.fault().error==ENOENT);
    assert(::rename(removed.c_str(),path.c_str())==0);
    samples(61,80);
    for(unsigned now=12000;now<24000;++now)owner.service(now);
    assert(owner.restarts()==1 && owner.errors()==2 && owner.droppedRecords()==0);
    assert(card.file.syncedBytes()==static_cast<off_t>(expected.size()));
    card.file.close();std::ifstream input(path,std::ios::binary);
    assert(std::string(std::istreambuf_iterator<char>(input),{})==expected);
    assert(::unlink(card.path)==0 && ::rmdir(dir)==0);
}
}
int main(){
    check(Fault::ShortWrite);check(Fault::WriteError);check(Fault::SyncError);
}
