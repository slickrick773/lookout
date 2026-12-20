// The capture file's bytes, and the ring that carries frames from the listener to the card.
#include "pcap_record.h"
#include "frame_ring.h"
#include "pcap_join.h"
#include <set>
#include <cassert>
#include <cstdio>
#include <vector>
static uint32_t get32(const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
static uint16_t get16(const uint8_t* p){return uint16_t(p[0]|p[1]<<8);}
// A card for the test: numbered files, each begun with the capture's header. Pulled, it refuses
// everything, and the file it had keeps what was synced and `extra` bytes more.
struct Card final : lookout::LogSink {
    std::vector<std::vector<uint8_t>> files;std::size_t safe=0;bool gone=false;
    void open() {uint8_t h[lookout::pcap::fileHeaderBytes];lookout::pcap::fileHeader(h);files.emplace_back(h,h+sizeof h);safe=sizeof h;}
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(gone)return false;
        if(files.empty())open();
        files.back().insert(files.back().end(),bytes,bytes+count);return true;
    }
    bool sync() override {if(gone)return false;if(!files.empty())safe=files.back().size();return true;}
    bool restart() override {if(gone)return false;open();return true;}
    void pull(std::size_t extra) {gone=true;if(!files.empty() && files.back().size()>safe+extra)files.back().resize(safe+extra);}
};
// What Wireshark would make of one file: the frames it reads from the start (each by its
// second), whether a record did not read, and whether the file ends inside one.
struct Read {std::vector<uint32_t> frames;bool bad=false,cut=false;};
static Read readFile(const std::vector<uint8_t>& f) {
    using namespace lookout::pcap;
    Read r;std::size_t at=fileHeaderBytes;
    if(f.size()<fileHeaderBytes || get32(f.data())!=magic){r.bad=true;return r;}
    while(at<f.size()) {
        if(f.size()-at<recordHeaderBytes){r.cut=true;break;}
        const uint8_t* p=f.data()+at;const uint32_t kept=get32(p+8),whole=get32(p+12);
        if(kept<radiotapBytes || kept>radiotapBytes+snapDefault || whole<kept || get32(p+4)>=1000000){r.bad=true;break;}
        if(f.size()-at<recordHeaderBytes+kept){r.cut=true;break;}
        if(p[recordHeaderBytes]!=0 || get16(p+recordHeaderBytes+2)!=radiotapBytes){r.bad=true;break;}
        r.frames.push_back(get32(p));at+=recordHeaderBytes+kept;
    }
    return r;
}
// A capture of `count` frames through the card's writer, the card pulled once `pullAt` bytes
// are written and put back a while later. What the files then hold.
struct Pulled {
    bool finished=false;            // Everything reached a file and was synced.
    std::size_t files=0,unread=0;   // Files made, and files with a record that does not read.
    bool cutElsewhere=false;        // A file other than the pulled one ends inside a record.
    uint32_t missing=0,joins=0;     // Frames whole in no file; files given the start of a record.
    bool reads() const {return finished && files>=2 && !unread && !cutElsewhere && !missing;}
};
static Pulled pullAfter(bool joined,std::size_t pullAt,std::size_t extra) {
    using namespace lookout::pcap;
    constexpr uint32_t count=300;
    std::vector<uint8_t> stream;
    for(uint32_t i=0;i<count;++i) {
        std::vector<uint8_t> frame(24+(i*37)%290,uint8_t(i));uint8_t out[Join::most];
        const std::size_t n=record(out,sizeof out,uint64_t(i+1)*1000000+i,frame.data(),frame.size(),uint8_t(1+i%11),-40);
        assert(n);stream.insert(stream.end(),out,out+n);
    }
    Card card;JoinedSink join(card);
    static uint8_t ring[8192];
    lookout::StorageOwner::Settings how;how.chunk=100;how.flushAt=100;how.flushEveryMs=1;how.syncEveryMs=7;how.retryEveryMs=2;
    lookout::StorageOwner owner(ring,sizeof ring,joined?static_cast<lookout::LogSink&>(join):card,how);
    std::size_t fed=0;uint32_t now=0,backAt=0;bool pulled=false;std::size_t pulledFile=~std::size_t(0);
    Pulled result;
    while(fed<stream.size() || owner.waiting() || owner.unsynced()) {
        ++now;
        // The card task hands the listener's bytes over in pieces that take no notice of records;
        // a full queue refuses a piece, which waits and is offered again.
        for(int pieces=0;pieces<3 && fed<stream.size();++pieces){const std::size_t piece=std::min<std::size_t>(97,stream.size()-fed);if(!owner.append(stream.data()+fed,piece))break;fed+=piece;}
        if(!pulled && owner.writtenBytes()>=pullAt){card.pull(extra);pulled=true;pulledFile=card.files.size()-1;backAt=now+40;}
        if(pulled && card.gone && now>=backAt)card.gone=false;
        owner.service(now);
        if(now>200000)return result;                          // It never finished.
    }
    result.finished=owner.finish(now) && pulled;
    result.files=card.files.size();result.joins=join.joins();
    std::set<uint32_t> seen;
    for(std::size_t i=0;i<card.files.size();++i) {
        const Read r=readFile(card.files[i]);
        if(r.bad)++result.unread;
        if(r.cut && i!=pulledFile)result.cutElsewhere=true;
        seen.insert(r.frames.begin(),r.frames.end());
    }
    for(uint32_t i=1;i<=count;++i)if(!seen.count(i))++result.missing;
    return result;
}
int main() {
    using namespace lookout::pcap;
    uint8_t h[fileHeaderBytes];fileHeader(h,256);
    assert(get32(h)==magic && get16(h+4)==2 && get16(h+6)==4 && get32(h+16)==256+radiotapBytes && get32(h+20)==127);
    assert(frequency(1)==2412 && frequency(6)==2437 && frequency(13)==2472 && frequency(14)==2484 && frequency(36)==5180 && frequency(165)==5825 && frequency(0)==0 && frequency(20)==0);
    // A beacon of 100 bytes with its 4 check bytes: 96 kept, nothing cut.
    std::vector<uint8_t> frame(100);for(size_t i=0;i<frame.size();++i)frame[i]=uint8_t(i);
    uint8_t out[512];
    std::size_t n=record(out,sizeof out,3500001,frame.data(),frame.size(),6,-61);
    assert(n==recordHeaderBytes+radiotapBytes+96 && n==recordBytes(100));
    assert(get32(out)==3 && get32(out+4)==500001 && get32(out+8)==radiotapBytes+96 && get32(out+12)==radiotapBytes+96);
    const uint8_t* r=out+recordHeaderBytes;
    assert(r[0]==0 && get16(r+2)==radiotapBytes && get32(r+4)==0x2A && r[8]==0 && get16(r+10)==2437 && get16(r+12)==0x0080 && int8_t(r[14])==-61);
    assert(r[radiotapBytes]==0 && r[radiotapBytes+95]==95);
    // A long data frame is cut at the snap length, and says how long it was.
    std::vector<uint8_t> big(1504,7);
    n=record(out,sizeof out,0,big.data(),big.size(),149,-70,256);
    assert(n==recordHeaderBytes+radiotapBytes+256 && get32(out+8)==radiotapBytes+256 && get32(out+12)==radiotapBytes+1500 && get16(out+recordHeaderBytes+10)==5745 && get16(out+recordHeaderBytes+12)==0x0100);
    // Too little room: nothing; a frame shorter than its check bytes: a record with no body.
    assert(record(out,40,0,frame.data(),frame.size(),6,-60)==0);
    assert(record(out,sizeof out,0,frame.data(),3,6,-60)==recordHeaderBytes+radiotapBytes);
    {   // Real time once the clock is set; the count from the start while it is not.
        assert(timeOffset(1764633600LL*1000000+250,9000,4000)==1764633600LL*1000000+250-9000);
        assert(timeOffset(5000000,9000,4000)==-4000);
        n=record(out,sizeof out,uint64_t(1764633600LL*1000000+250),frame.data(),frame.size(),1,-50);
        assert(get32(out)==1764633600u && get32(out+4)==250);
        // Read again while undated, and when the clock was set since; left alone otherwise.
        assert(wantsStamp(false,0,0) && wantsStamp(false,3,3));
        assert(!wantsStamp(true,0,0) && !wantsStamp(true,4,4));
        assert(wantsStamp(true,4,3) && wantsStamp(true,0,0xFFFFFFFFu));
    }
    {   // The node link's frames to this handheld are left out; a stranger's ESP-NOW and other action frames are not.
        const uint8_t own[6]={0x02,0x11,0x22,0x33,0x44,0x55},other[6]={0x02,0x66,0x77,0x88,0x99,0xAA};
        std::vector<uint8_t> f(60,0);f[0]=0xD0;std::memcpy(&f[4],own,6);f[24]=127;f[25]=0x18;f[26]=0xFE;f[27]=0x34;
        assert(ourLink(f.data(),f.size(),own));
        assert(!ourLink(f.data(),f.size(),other));
        assert(!ourLink(f.data(),27,own));
        auto g=f;g[24]=4;assert(!ourLink(g.data(),g.size(),own));           // Public action, not vendor.
        g=f;g[27]=0x35;assert(!ourLink(g.data(),g.size(),own));             // Another maker's number.
        g=f;g[0]=0x80;assert(!ourLink(g.data(),g.size(),own));              // A beacon.
        assert(!ourLink(nullptr,60,own) && !ourLink(f.data(),f.size(),nullptr));
    }
    {   // The ring: records in whole, out in order, across the wrap, with what does not fit counted.
        std::vector<uint8_t> room(100);lookout::FrameRing ring(room.data(),room.size());
        auto put=[&](uint8_t tag,std::size_t bytes){uint8_t* p=ring.reserve(bytes);if(!p)return false;std::memset(p,tag,bytes);ring.commit(bytes);return true;};
        std::vector<uint8_t> got;
        auto drain=[&]{std::size_t bytes;while(const uint8_t* p=ring.peek(bytes)){got.insert(got.end(),p,p+bytes);ring.release(bytes);}};
        assert(put(1,30) && put(2,30) && put(3,30) && !put(4,30) && ring.dropped()==1);   // 90 of 100 used: the fourth does not fit.
        drain();assert(got.size()==90 && got[0]==1 && got[30]==2 && got[89]==3 && ring.used()==0);
        got.clear();
        assert(put(5,30));                                  // 90..100 is too short: it goes to the start, the end skipped.
        assert(put(6,20));drain();
        assert(got.size()==50 && got[0]==5 && got[29]==5 && got[30]==6 && got[49]==6);
        got.clear();
        for(int lap=0;lap<50;++lap){assert(put(uint8_t(10+lap%7),17+lap%13));drain();assert(!got.empty() && got.front()==uint8_t(10+lap%7));got.clear();}
        assert(!ring.reserve(101) && !ring.reserve(0) && ring.dropped()==1);           // Never larger than the ring; nothing is not a record.
    }
    {   // Records followed as bytes pass: a sync inside a record keeps its start for the next file.
        uint8_t a[Join::most],b[Join::most];std::vector<uint8_t> f(64,9);
        const std::size_t na=record(a,sizeof a,1000000,f.data(),f.size(),6,-50),nb=record(b,sizeof b,2000000,f.data(),40,6,-50);
        Join j;std::size_t back=7;
        j.wrote(a,na);j.synced();assert(j.rewind(back)!=nullptr && back==0);          // Between two records: nothing to put back.
        j.wrote(b,5);j.synced();j.wrote(b+5,nb-5);                                   // Synced five bytes into the header ...
        const uint8_t* start=j.rewind(back);assert(back==5 && !std::memcmp(start,b,5));
        j.wrote(b+5,30);j.synced();j.wrote(b+35,nb-35);j.wrote(a,na);                // ... and then inside the body, a whole record later.
        start=j.rewind(back);assert(back==35 && !std::memcmp(start,b,35));
        j.wrote(b+35,nb-35);j.synced();j.rewind(back);assert(back==0);
        uint8_t wild[32]{};wild[8]=0xFF;wild[9]=0xFF;                                // A length no record of ours has: the place is lost.
        j.wrote(wild,sizeof wild);assert(j.lost());j.synced();j.rewind(back);assert(back==0 && j.lost());
        j.clear();assert(!j.lost());
    }
    {   // A card pulled during a capture. The writer starts the next file from its last sync,
        // wherever in a record that fell: without the join that file does not read.
        const Pulled plain=pullAfter(false,6000,0);
        assert(plain.finished && plain.files==2 && plain.unread==1 && plain.missing>0);
        uint32_t joinedFiles=0;
        for(std::size_t pullAt=300;pullAt<30000;pullAt+=613)for(std::size_t extra:{std::size_t(0),std::size_t(9),std::size_t(160)}) {
            const Pulled p=pullAfter(true,pullAt,extra);
            assert(p.reads());joinedFiles+=p.joins;
        }
        assert(joinedFiles>100);                                  // Nearly every pull fell inside a record.
    }
    std::printf("pcap capture: file and record bytes as Wireshark reads them, in real time, without the node link; the ring keeps records whole and in order; a file begun after a card pull starts on a whole record\n");
}
