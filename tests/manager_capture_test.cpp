// CAPTURE on a manager (src/manager_capture.h), on the desk: a whole capture written to a made-up card under
// build/manager-capture and read back as Wireshark would read it; the handheld's folder and name; the node
// link's frames to this board left out; REC CAPTURE's rule; the clock read again when it is set; what there
// was no room for counted; a card that refuses a write, a header or a stop. Made-up frames from locally
// administered addresses; no place and no name in any of it.
#include "manager_capture.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>
namespace mc=lookout::manager::capture;
namespace fs=std::filesystem;
using namespace lookout::pcap;
using Did=mc::Run::Did;
namespace {
uint32_t get32(const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
uint16_t get16(const uint8_t* p){return uint16_t(p[0]|p[1]<<8);}
const uint8_t own[6]={0x02,0x00,0x5E,0x00,0x00,0x01},other[6]={0x02,0x00,0x5E,0x00,0x00,0x02};
const int64_t realUs=1766620800LL*1000000;                 // A day in December 2025, for a clock that has been set.
const char* top="build/manager-capture";

// A frame as the kit hands it over, without check bytes: a beacon from a made-up sender numbered `tag`.
std::vector<uint8_t> beacon(uint16_t tag,std::size_t length=96) {
    std::vector<uint8_t> f(length,uint8_t(tag));
    f[0]=0x80;f[1]=0;std::memset(&f[4],0xFF,6);
    const uint8_t from[6]={0x02,0x00,0x00,0x00,uint8_t(tag>>8),uint8_t(tag)};
    std::memcpy(&f[10],from,6);std::memcpy(&f[16],from,6);
    return f;
}
// The node link's kind of frame (a vendor action frame with Espressif's number), to one board.
std::vector<uint8_t> linkFrame(const uint8_t to[6],uint16_t tag) {
    std::vector<uint8_t> f=beacon(tag,80);
    f[0]=0xD0;std::memcpy(&f[4],to,6);f[24]=127;f[25]=0x18;f[26]=0xFE;f[27]=0x34;
    return f;
}
// A card that can be made to refuse: a new file's header, or what follows once `takes` more bytes are in.
struct Flaky final : mc::CardFile {
    using mc::CardFile::CardFile;
    bool refuseHeader=false,refuseData=false;std::size_t takes=~std::size_t(0);uint32_t headersAsked=0;
    bool put(int handle,const uint8_t* bytes,std::size_t count) override {
        const bool header=count==fileHeaderBytes && get32(bytes)==magic;
        if(header){++headersAsked;return !refuseHeader && mc::CardFile::put(handle,bytes,count);}
        if(refuseData)return false;
        if(count>takes){mc::CardFile::put(handle,bytes,takes);takes=~std::size_t(0);refuseData=true;return false;}   // A short write.
        if(takes!=~std::size_t(0))takes-=count;
        return mc::CardFile::put(handle,bytes,count);
    }
};
struct Bench {
    std::string root;std::vector<uint8_t> ring,queue;Flaky file;std::unique_ptr<mc::Run> run;
    int64_t timer=7000000,wallBase=realUs;bool carded=true;uint32_t taps=0;
    explicit Bench(const char* name,std::size_t ringBytes=mc::Run::frameRingBytes)
        : root(std::string(top)+"/"+name),ring(ringBytes),queue(mc::Run::queueBytes),file((fs::create_directories(root),root.c_str())) {
        run=std::make_unique<mc::Run>(ring.data(),ring.size(),queue.data(),queue.size(),file);run->own(own);
    }
    uint32_t ms() const {return uint32_t(timer/1000);}
    Did step() {timer+=20000;return run->service(ms(),timer,wallBase+timer,carded);}
    // The card's task for `forMs`, a turn every 20 ms. Whether `want` happened in that time.
    bool serve(uint32_t forMs,Did want=Did::Nothing) {bool seen=false;for(uint32_t t=0;t<forMs;t+=20){const Did did=step();if(want!=Did::Nothing && did==want)seen=true;}return seen;}
    void hear(const std::vector<uint8_t>& f,int8_t signal=-50,uint8_t channel=1) {timer+=1000;++taps;run->tap(f.data(),f.size(),signal,channel,timer);}
    std::string path(int number) const {char page[mc::pathRoom];assert(mc::filePage(page,sizeof page,number));return root+page;}
};
// What Wireshark would make of a file.
struct Rec {uint32_t sec,usec,kept,whole;uint16_t mhz,band,tag;int8_t signal;uint8_t kind;};
struct Read {std::vector<Rec> recs;bool there=false,bad=false,cut=false;std::size_t bytes=0;};
Read readFile(const std::string& path) {
    Read r;std::ifstream in(path,std::ios::binary);
    if(!in)return r;
    r.there=true;
    const std::vector<uint8_t> f{std::istreambuf_iterator<char>(in),{}};
    r.bytes=f.size();
    if(f.size()<fileHeaderBytes || get32(f.data())!=magic || get16(f.data()+4)!=2 || get16(f.data()+6)!=4 ||
       get32(f.data()+16)!=snapDefault+radiotapBytes || get32(f.data()+20)!=linkRadiotap){r.bad=true;return r;}
    for(std::size_t at=fileHeaderBytes;at<f.size();) {
        if(f.size()-at<recordHeaderBytes){r.cut=true;break;}
        const uint8_t* p=f.data()+at;const uint32_t kept=get32(p+8),whole=get32(p+12);
        if(kept<radiotapBytes || kept>radiotapBytes+snapDefault || whole<kept || get32(p+4)>=1000000){r.bad=true;break;}
        if(f.size()-at<recordHeaderBytes+kept){r.cut=true;break;}
        const uint8_t* t=p+recordHeaderBytes;
        if(t[0]!=0 || get16(t+2)!=radiotapBytes || get32(t+4)!=0x2A){r.bad=true;break;}
        const uint8_t* body=t+radiotapBytes;const uint32_t length=kept-radiotapBytes;
        r.recs.push_back({get32(p),get32(p+4),length,whole-uint32_t(radiotapBytes),get16(t+10),get16(t+12),
                          length>=16?uint16_t(body[14]<<8|body[15]):uint16_t(0),int8_t(t[14]),length?body[0]:uint8_t(0)});
        at+=recordHeaderBytes+kept;
    }
    return r;
}
// The capture files a card holds, in order of name.
std::vector<std::string> captures(const std::string& root) {
    std::vector<std::string> names;
    for(const auto& each:fs::directory_iterator(root+"/Lookout/Logs/Captures"))if(each.path().extension()==".pcap")names.push_back(each.path().string());
    std::sort(names.begin(),names.end());
    return names;
}
std::string slurp(const char* path) {std::ifstream in(path);std::stringstream whole;whole<<in.rdbuf();return whole.str();}
}
int main() {
    fs::remove_all(top);
    {   // The handheld's folder and the handheld's name, by its own table and by its own source.
        char page[96];
        assert(mc::folderPage(page,sizeof page) && !std::strcmp(page,"/Lookout/Logs/Captures"));
        assert(mc::filePage(page,sizeof page,7) && !std::strcmp(page,"/Lookout/Logs/Captures/lookout_capture_007.pcap"));
        assert(!mc::filePage(page,sizeof page,-1) && !mc::filePage(page,sizeof page,mc::mostNumbers) && !mc::filePage(page,10,7));
        const std::string handheld=slurp("firmware/ws_c5_35/src/main.cpp");
        if(!handheld.empty()) {                                // Not in a copy without the firmware.
            assert(handheld.find("static Sink sink(\"lookout_capture\",\"pcap\",reinterpret_cast<const char*>(fileHeader),8);")!=std::string::npos);
            assert(handheld.find("\"%s/%s_%03d.%s\",dir,stem,n,extension")!=std::string::npos);
            assert(handheld.find("constexpr size_t frameRingBytes=256*1024,captureQueueBytes=128*1024;")!=std::string::npos);
        }
        assert(mc::Run::frameRingBytes==256*1024 && mc::Run::queueBytes==128*1024);
    }
    {   // A whole capture, the clock set before it began.
        Bench b("whole");
        b.hear(beacon(900));                                   // Before any capture: not taken.
        assert(!b.run->status(b.ms(),true).running && b.run->counts().frames==0);
        b.carded=false;b.run->turn(true);assert(!b.serve(100,Did::Started) && !b.run->status(b.ms(),false).card);   // No card: it waits.
        b.carded=true;assert(b.step()==Did::Started);
        auto s=b.run->status(b.ms(),true);
        assert(s.running && s.card && s.frames==0 && s.file==-1 && s.seconds==0);
        assert(b.run->counts().clockReads==1 && b.run->counts().dated && b.run->counts().captures==1);
        struct Sent {uint16_t tag;int64_t at;std::size_t length;int8_t signal;};std::vector<Sent> sent;uint32_t bytes=0;
        for(uint16_t i=0;i<200;++i) {
            const std::size_t length=24+(i*37u)%330;           // Some longer than the 256 kept.
            const int8_t signal=int8_t(-40-i%50);
            b.hear(beacon(i,length),signal);sent.push_back({i,b.timer,length,signal});bytes+=uint32_t(recordBytes(length+4));
            if(i%20==0)b.hear(linkFrame(own,uint16_t(5000+i)));            // The link's own, to this board: left out.
            if(i%40==0){b.hear(linkFrame(other,uint16_t(6000+i)));sent.push_back({uint16_t(6000+i),b.timer,80,-50});bytes+=uint32_t(recordBytes(84));}   // One board to another: kept.
            if(i%10==0)b.step();
        }
        b.serve(1500);
        s=b.run->status(b.ms(),true);
        assert(s.running && s.frames==sent.size() && s.lost==0 && s.bytes==bytes && s.channel==1 && s.file==0 && s.seconds>=1);
        auto c=b.run->counts();
        assert(c.frames==205 && c.linkLeftOut==10 && c.noRoom==0 && c.writeFailures==0 && c.filesJoined==0 && b.taps==216);
        assert(b.file.writing() && b.file.number()==0);
        b.run->turn(false);assert(b.serve(100,Did::Stopped));
        s=b.run->status(b.ms(),true);c=b.run->counts();
        assert(!s.running && !c.closing && s.file==0 && s.frames==205 && c.bytes==bytes && c.written==bytes && c.waiting==0 && !b.file.writing());
        const uint32_t stopped=s.seconds;b.serve(3000);assert(b.run->status(b.ms(),true).seconds==stopped);   // The time stands once it has stopped.
        const Read r=readFile(b.path(0));
        assert(r.there && !r.bad && !r.cut && r.bytes==fileHeaderBytes+bytes && r.recs.size()==sent.size());
        for(std::size_t i=0;i<sent.size();++i) {
            const Rec& got=r.recs[i];const int64_t at=realUs+sent[i].at;
            assert(got.tag==sent[i].tag && got.sec==uint32_t(at/1000000) && got.usec==uint32_t(at%1000000));
            assert(got.whole==sent[i].length && got.kept==(sent[i].length<256?sent[i].length:256u));
            assert(got.mhz==2412 && got.band==0x0080 && got.signal==sent[i].signal && got.kind==(sent[i].tag>=6000?0xD0:0x80));
        }
        // The next capture is the next file; a name in capitals is taken too, and another kind of file is not.
        b.run->turn(true);assert(b.step()==Did::Started);
        assert(b.run->status(b.ms(),true).file==-1 && b.run->counts().frames==0);             // This capture's own counts and file.
        b.hear(beacon(1));b.serve(1500);b.run->turn(false);assert(b.serve(100,Did::Stopped));
        assert(b.run->status(b.ms(),true).file==1 && readFile(b.path(1)).recs.size()==1 && readFile(b.path(0)).recs.size()==205);
        {std::ofstream(b.root+"/Lookout/Logs/Captures/LOOKOUT_CAPTURE_002.PCAP")<<"x";std::ofstream(b.root+"/Lookout/Logs/Captures/lookout_capture_003.csv")<<"x";}
        b.run->turn(true);b.step();b.hear(beacon(2));b.serve(1500);b.run->turn(false);assert(b.serve(100,Did::Stopped));
        assert(b.run->status(b.ms(),true).file==3 && readFile(b.path(3)).recs.size()==1 && b.file.files()==3 && b.run->counts().captures==3);
    }
    {   // REC CAPTURE, as the handheld's loop has it.
        Bench b("with-recording");
        const auto rec=[&](bool recording,bool setting){b.run->recording(recording,setting);b.step();return b.run->status(b.ms(),true).running;};
        assert(!rec(false,true) && !rec(false,true));
        assert(rec(true,true) && b.run->counts().withRecording==1);                // It starts with a recording ...
        assert(rec(true,true) && rec(true,false));                                 // (the setting switched off meanwhile changes nothing)
        b.hear(beacon(3));
        assert(!rec(false,false) && !b.run->wanted());                             // ... and stops with it.
        b.serve(600);assert(!b.run->counts().closing && readFile(b.path(0)).recs.size()==1);
        assert(!rec(true,false) && !rec(false,false));                             // Off: a recording starts none.
        assert(!rec(true,false) && !rec(true,true) && !rec(false,true));           // Switched on during a recording: not that one.
        b.run->turn(true);assert(rec(false,true));                                 // Started by hand ...
        assert(rec(true,true) && b.run->counts().withRecording==1);                // ... a recording finds it running and does not count it its own ...
        assert(rec(false,true) && b.run->wanted());                                // ... and leaves it running when it ends.
        b.run->turn(false);b.serve(600);
        assert(rec(true,true) && b.run->counts().withRecording==2);
        b.run->turn(false);assert(!rec(true,true));                                // Stopped by hand during the recording: it stays stopped,
        assert(!rec(false,true) && !rec(false,true) && !b.run->wanted());          // and the recording's end starts nothing.
    }
    {   // The clock: no real time at the start, then set, then put right.
        Bench b("clock");b.wallBase=0;                         // A clock never set counts from the board's start.
        b.run->turn(true);assert(b.step()==Did::Started);
        const int64_t began=b.timer;
        assert(!b.run->counts().dated && b.run->counts().clockReads==1);
        b.timer+=1500000;b.hear(beacon(1));const int64_t first=b.timer-began;
        b.serve(2000);assert(b.run->counts().clockReads==1);                       // Looked at each turn; nothing to count.
        b.wallBase=realUs;b.run->clockSets(1);b.step();                            // A handheld said the time.
        assert(b.run->counts().dated && b.run->counts().clockReads==2);
        b.hear(beacon(2));const int64_t second=realUs+b.timer;
        b.serve(2000);assert(b.run->counts().clockReads==2);                       // Set once, read once.
        b.wallBase=realUs+310LL*1000000;b.run->clockSets(2);b.step();              // It had come up 310 s behind, and was put right.
        assert(b.run->counts().clockReads==3);
        b.hear(beacon(3));const int64_t third=realUs+310LL*1000000+b.timer;
        b.run->turn(false);assert(b.serve(100,Did::Stopped));
        const Read r=readFile(b.path(0));
        assert(!r.bad && !r.cut && r.recs.size()==3);
        assert(r.recs[0].sec==uint32_t(first/1000000) && r.recs[0].usec==uint32_t(first%1000000) && r.recs[0].sec==1);   // Since the capture began.
        assert(r.recs[1].sec==uint32_t(second/1000000) && r.recs[1].usec==uint32_t(second%1000000));
        assert(r.recs[2].sec==uint32_t(third/1000000) && r.recs[2].sec-r.recs[1].sec>=310);
        // Real time found with no setting counted (the clock chip's, say): read and counted once.
        Bench chip("clock-chip");chip.wallBase=0;
        chip.run->turn(true);chip.step();chip.wallBase=realUs;chip.serve(200);
        assert(chip.run->counts().dated && chip.run->counts().clockReads==2);
    }
    {   // No room between the listener and the card: frames are let go whole, and counted.
        Bench b("no-room",4096);
        b.run->turn(true);b.step();
        for(uint16_t i=0;i<100;++i)b.hear(beacon(i,200));                          // 236 bytes each, and nobody taking them.
        auto c=b.run->counts();
        assert(c.noRoom>0 && c.frames>0 && c.frames+c.noRoom==100 && b.run->status(b.ms(),true).lost==c.noRoom);
        b.serve(1500);b.run->turn(false);assert(b.serve(100,Did::Stopped));
        const Read r=readFile(b.path(0));
        assert(!r.bad && !r.cut && r.recs.size()==c.frames && r.recs.front().tag==0);
        for(std::size_t i=1;i<r.recs.size();++i)assert(r.recs[i].tag==r.recs[i-1].tag+1);   // What was kept is the first of them, in order.
    }
    {   // The card refuses a write and is still there: a new file, begun on a whole record, and nothing missing.
        uint32_t joined=0;
        // The first before anything was synced (the new file then begins the capture again); the rest after a
        // sync, which falls where it falls in a record.
        for(std::size_t takes:{std::size_t(700),std::size_t(30011),std::size_t(41000),std::size_t(52345)}) {
            char name[32];std::snprintf(name,sizeof name,"refused-%u",unsigned(takes));
            Bench b(name);b.file.takes=takes;
            b.run->turn(true);b.step();
            bool said=false;
            for(uint16_t i=0;i<300;++i) {
                b.hear(beacon(i,24+(i*37u)%290));
                if(i%5==0)b.serve(200);
                if(b.file.refuseData && b.file.refusing())said=true;
                if(b.file.refuseData && i>=200)b.file.refuseData=false;            // The card takes writes again.
            }
            b.serve(6000);b.run->turn(false);assert(b.serve(6000,Did::Stopped));
            const auto c=b.run->counts();
            assert(c.frames==300 && c.noRoom==0 && c.writeFailures>0 && c.waiting==0 && said && b.run->status(b.ms(),true).card);
            assert(b.file.files()>=2 && b.file.files()<=5);                        // A new file every five seconds at most, though each was made and took nothing.
            joined+=c.filesJoined;
            // A file the card never synced is gone, all of it in the next: one file when the refusal came
            // before any sync, else the refused one and the one that followed it.
            const auto left=captures(b.root);
            assert(left.size()==(takes<1000?1u:2u) && b.file.removed()==b.file.files()-left.size());
            std::set<uint16_t> seen;
            for(std::size_t n=0;n<left.size();++n) {
                const Read r=readFile(left[n]);
                assert(r.there && !r.bad && (!r.cut || (n==0 && left.size()==2)));   // Only the file that was refused may end inside a record.
                for(const Rec& each:r.recs)seen.insert(each.tag);
            }
            assert(seen.size()==300);
        }
        assert(joined>=2);                                                         // Most of those fell inside a record.
    }
    {   // No file to be had while a capture runs: the page is told NO CARD, and the card is asked every five seconds.
        Bench b("no-file");b.file.refuseHeader=true;
        b.run->turn(true);b.step();
        for(uint16_t i=0;i<50;++i)b.hear(beacon(i));
        b.serve(21000);
        assert(b.run->status(b.ms(),true).running && !b.run->status(b.ms(),true).card && b.run->status(b.ms(),true).file==-1);
        assert(b.file.headersAsked>=4 && b.file.headersAsked<=6 && b.file.removed()==b.file.headersAsked && b.file.files()==0);
        assert(!fs::exists(b.path(0)) && fs::is_empty(b.root+"/Lookout/Logs/Captures"));          // No empty file left for each try.
        b.file.refuseHeader=false;b.serve(6000);
        assert(b.run->status(b.ms(),true).card && b.run->status(b.ms(),true).file==0);            // The number it was first refused, not a later one.
        b.run->turn(false);assert(b.serve(100,Did::Stopped) && readFile(b.path(0)).recs.size()==50);
    }
    {   // A stop the card will not take: tried again less and less often, and no new capture meanwhile.
        Bench b("no-stop");
        b.run->turn(true);b.step();
        for(uint16_t i=0;i<40;++i)b.hear(beacon(i));
        b.serve(1500);b.hear(beacon(40));b.file.refuseData=true;b.file.refuseHeader=true;
        const uint32_t before=b.file.headersAsked;
        b.run->turn(false);assert(!b.serve(62000,Did::Stopped));
        auto c=b.run->counts();
        assert(c.closing && !c.running && c.stopTries>=5 && c.stopTries<=8);                      // Every half second would be 124.
        assert(b.file.headersAsked-before<=14);                                                   // Sixty-two seconds, a file asked for every five.
        b.run->turn(true);assert(!b.serve(1000,Did::Started) && !b.run->status(b.ms(),true).card);
        b.run->turn(false);b.file.refuseData=false;b.file.refuseHeader=false;
        assert(b.serve(31000,Did::Stopped));
        std::set<uint16_t> seen;
        for(const auto& name:captures(b.root)){const Read r=readFile(name);assert(!r.bad);for(const Rec& each:r.recs)seen.insert(each.tag);}
        assert(seen.size()==41 && captures(b.root).size()<=2);
        b.run->turn(true);assert(b.serve(100,Did::Started));                                      // And then a new one starts.
    }
    {   // The card pulled under an open file, and put back: the file is neither closed nor removed, nothing is
        // sent while the card is out, and the next file is a new one.
        Bench b("pulled");
        const uint8_t some[32]{};
        assert(b.file.write(some,sizeof some) && b.file.writing() && b.file.files()==1);
        const int first=b.file.number();
        b.file.card(false);
        assert(!b.file.writing() && b.file.refusing() && !b.file.write(some,sizeof some) && !b.file.sync() && !b.file.restart());
        assert(b.file.files()==1 && b.file.removed()==0);
        b.file.card(true);
        assert(!b.file.write(some,sizeof some) && b.file.restart() && b.file.writing() && b.file.number()!=first && b.file.files()==2);
        assert(b.file.removed()==0 && b.file.write(some,sizeof some) && b.file.sync());
        char page[96];assert(mc::filePage(page,sizeof page,first) && fs::exists(b.root+page));
        b.file.close();
    }
    {   // No card at all: nothing made, nothing thrown.
        Bench b("gone");fs::remove_all(b.root);fs::remove_all(std::string(top)+"/gone");
        std::ofstream(std::string(top)+"/gone")<<"not a folder";
        assert(mc::newNumber(b.root.c_str())==-1);
        b.run->turn(true);b.step();b.hear(beacon(1));b.serve(1500);
        assert(b.file.refusing() && b.file.files()==0 && !b.run->status(b.ms(),true).card && b.run->counts().writeFailures>0);
    }
    std::printf("manager capture: the handheld's folder, name and bytes on a made-up card, read back whole; the link's frames to this board left out; "
                "REC CAPTURE starts and stops it with a recording and leaves one begun by hand; the clock read again when set; no room, a refused write, "
                "a refused header and a refused stop counted and bounded\n");
}
