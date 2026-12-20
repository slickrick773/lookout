// Interrupt numbered rows at byte boundaries, then drive the normal owner stop/drain.
#include "recording_file.h"
#include "storage_owner.h"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
using namespace lookout;
struct Card : LogSink {
    RecordingFile file;
    char path[64]="";
    int calls=0,failAt=2;
    size_t keep=0;
    bool failSync=false;
    Card(){
        char pattern[]="/tmp/recording-test-XXXXXX";
        int fd=mkstemp(pattern);assert(fd>=0);::close(fd);::unlink(pattern);
        std::strcpy(path,pattern);assert(file.create(path));
        assert(file.write(reinterpret_cast<const uint8_t*>("header\n"),7));assert(file.sync());
    }
    ~Card(){file.close();::unlink(path);}
    bool write(const uint8_t* p,size_t n) override{
        if(++calls==failAt){assert(file.write(p,std::min(n,keep)));return false;}
        return file.write(p,n);
    }
    bool sync() override{if(failSync){failSync=false;return false;}return file.sync();}
    bool restart() override{return file.resume(path);}
};
int main(){
    for(size_t cut=0;cut<=32;++cut){
        Card card;card.keep=cut;card.failSync=true;
        uint8_t ring[1024];StorageOwner::Settings cfg;cfg.chunk=32;cfg.flushAt=32;
        StorageOwner owner(ring,sizeof ring,card,cfg);
        std::string expected="header\n";
        for(unsigned i=0;i<50;++i){
            std::string line="row,"+std::to_string(i)+"\n";
            assert(owner.append(line.data(),line.size()));expected+=line;
        }
        owner.service(100);owner.service(101);
        assert(owner.finish(102));
        assert(owner.errors()==2 && owner.restarts()==2 && owner.droppedRecords()==0);
        card.file.close();std::ifstream f(card.path);
        assert(std::string(std::istreambuf_iterator<char>(f),{})==expected);
    }
    Card card;
    const uint8_t one='1',two='2';
    assert(card.file.write(&one,1));assert(card.restart());
    assert(!card.file.write(&two,1));
    assert(card.file.fault().stage==RecordingFault::TailMismatch && card.file.fault().error==0 && card.file.fault().offset==7);
    assert(card.restart());assert(card.file.write(&one,1));assert(card.file.sync());
    card.file.close();
    {std::fstream swapped(card.path,std::ios::in|std::ios::out);swapped.put('X');}
    assert(!card.restart());
    assert(card.file.fault().stage==RecordingFault::PrefixMismatch && card.file.fault().offset==8);
    assert(!card.file.write(&one,1) && card.file.fault().stage==RecordingFault::Closed);
    // A long file is proved by its two ends, not read whole: a change in its last bytes before
    // the sync point or in its first is caught, whatever lies between, and what was written
    // after the sync is still compared byte for byte.
    for(const long where:{0L,100L,-1L,-200L}) {
        Card big;std::string body(6000,'r');
        for(std::size_t i=0;i<body.size();++i)body[i]=static_cast<char>('a'+i%23);
        assert(big.file.write(reinterpret_cast<const uint8_t*>(body.data()),body.size()) && big.file.sync());
        const long synced=7+static_cast<long>(body.size());
        assert(big.file.write(&one,1));                              // One byte past the sync, on the card.
        big.file.close();
        {std::fstream swapped(big.path,std::ios::in|std::ios::out);swapped.seekp(where<0?synced+where:where);swapped.put('#');}
        assert(!big.restart() && big.file.fault().stage==RecordingFault::PrefixMismatch && big.file.fault().offset==static_cast<uint32_t>(synced));
    }
    {
        Card big;std::string body(6000,'r');
        assert(big.file.write(reinterpret_cast<const uint8_t*>(body.data()),body.size()) && big.file.sync());
        assert(big.file.write(&one,1));
        assert(big.restart());                                       // Untouched: it reopens,
        assert(!big.file.write(&two,1) && big.file.fault().stage==RecordingFault::TailMismatch);   // and the unsynced byte must match.
        assert(big.restart() && big.file.write(&one,1) && big.file.write(&two,1) && big.file.sync());
        big.file.close();std::ifstream f(big.path);
        assert(std::string(std::istreambuf_iterator<char>(f),{})=="header\n"+body+"12");
        // Short of the sync point is another file altogether.
        assert(::truncate(big.path,3000)==0 && !big.restart() && big.file.fault().stage==RecordingFault::ResumeSize);
    }
}
