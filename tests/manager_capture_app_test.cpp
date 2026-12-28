// CAPTURE's page and the REC CAPTURE setting over a manager's capture (src/manager_capture.h), on the desk:
// Lookout's own app at the 4.3" board's 800 by 480, given the capture as the board gives it, and what the
// page then says at each turn against what the capture is doing. Made-up frames, a made-up card under
// build/manager-capture-app.
#include "lookout_app.h"
#include "manager_capture.h"
#include "manager_card.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
namespace mc=lookout::manager::capture;
namespace {
using K=lookout::LookoutApp;using R=lookout::ReconApp;
struct Words final : skateboard::Painter {
    std::vector<std::string> seen;
    void fill(skateboard::Rect,uint16_t) override {}
    void text(skateboard::Rect,const char* t,uint16_t,int) override {if(t)seen.emplace_back(t);}
    bool has(const char* w) const {for(const auto& s:seen)if(s==w)return true;return false;}
};
// The board's three callers in one: the radio's tap, the loop and the card's task, on a clock of its own.
struct Board {
    std::vector<uint8_t> ring=std::vector<uint8_t>(mc::Run::frameRingBytes),queue=std::vector<uint8_t>(mc::Run::queueBytes);
    mc::CardFile file;mc::Run run;int64_t timer=5000000;bool carded=true,recording=false;
    explicit Board(const char* root) : file((std::filesystem::create_directories(root),root)),run(ring.data(),ring.size(),queue.data(),queue.size(),file) {}
    uint32_t ms() const {return uint32_t(timer/1000);}
    void hear(uint8_t tag) {
        uint8_t f[120]{};f[0]=0x80;const uint8_t from[6]={0x02,0,0,0,0,tag};std::memcpy(f+10,from,6);
        timer+=1000;run.tap(f,sizeof f,-55,1,timer);
    }
    // A turn of the loop and of the card's task, 20 ms on.
    void turn(K& app) {
        timer+=20000;
        run.recording(recording,app.settings().captureWithRec());
        run.service(ms(),timer,1766620800LL*1000000+timer,carded);
        app.tick(ms());
    }
    void turns(K& app,int count) {for(int i=0;i<count;++i)turn(app);}
    // The page takes its figures afresh every two seconds, on a handheld and here: turns until it next has,
    // and what the capture said its time was then.
    uint32_t shown(K& app) {
        const uint32_t beat=ms()/2000;
        while(ms()/2000==beat)turn(app);
        return run.status(ms(),carded).seconds;
    }
};
std::string clock(uint32_t seconds) {char text[16];std::snprintf(text,sizeof text,"%02u:%02u",unsigned(seconds/60),unsigned(seconds%60));return text;}
Board* board=nullptr;
Words drawn(K& app,skateboard::Size size) {Words w;app.paint(w,size,app.theme());return w;}
}
int main() {
    std::filesystem::remove_all("build/manager-capture-app");
    const skateboard::Size size{800,480};
    skateboard::Input input;
    auto made=std::make_unique<K>(input,size,lookout::LookoutFeeds{});K& app=*made;
    assert(app.valid());
    // Before the capture is given: CAPTURE is there and cannot be opened.
    app.perform(K::OpenMenu);app.perform(K::WifiBase+7);assert(app.child()!=K::Recon);
    Board b("build/manager-capture-app/card");board=&b;
    app.captureSource([](void*){return mc::shown<R::CaptureStatus>(board->run.status(board->ms(),board->carded));},
                      [](void*,bool on){board->run.turn(on && board->carded);},nullptr);
    app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::WifiBase+7);
    assert(app.child()==K::Recon && app.recon().page()==R::Capture);
    b.shown(app);
    {const Words w=drawn(app,size);assert(w.has("IDLE") && w.has("NONE") && w.has("START") && w.has("0") && w.has("-"));}
    // START: the page says so once the card's task has begun it, and its counts are the capture's.
    app.perform(R::Record);assert(b.run.wanted());
    b.turn(app);assert(b.run.on());
    for(uint8_t i=0;i<37;++i)b.hear(i);
    b.turns(app,60);
    {const uint32_t seconds=b.shown(app);const Words w=drawn(app,size);
     assert(seconds>=1 && w.has(clock(seconds).c_str()) && !w.has("00:00"));
     assert(w.has("CAPTURING") && w.has("37") && w.has("5 kB") && w.has("CAP 000") && w.has("1") && w.has("STOP") && !w.has("NONE"));
     assert(b.run.counts().bytes==37*(16+16+120) && b.run.counts().bytes/1024==5);}
    // STOP: idle again, the file and the counts left on the page as the capture left them.
    app.perform(R::Record);assert(!b.run.wanted());
    {const uint32_t seconds=b.shown(app);const Words w=drawn(app,size);
     assert(w.has("IDLE") && w.has("37") && w.has("CAP 000") && w.has(clock(seconds).c_str()) && w.has("START") && !b.run.closing());}
    assert(std::filesystem::file_size("build/manager-capture-app/card/Lookout/Logs/Captures/lookout_capture_000.pcap")==24+37*(16+16+120));
    // REC CAPTURE off, as a new board has it: a recording starts none.
    assert(!app.settings().captureWithRec());
    b.recording=true;b.turns(app,5);assert(!b.run.on());
    b.recording=false;b.turns(app,5);
    // REC CAPTURE on, as the settings keep it: a capture with the recording, and the page told of it.
    {auto kept=app.settings().values();kept.captureWithRec=true;app.loadSettings(kept);}
    assert(app.settings().captureWithRec());
    app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::WifiBase+7);
    b.recording=true;b.turns(app,5);assert(b.run.on());
    b.hear(1);b.hear(2);b.turns(app,60);b.shown(app);
    {const Words w=drawn(app,size);assert(w.has("CAPTURING") && w.has("2") && w.has("CAP 001") && w.has("STOP"));}
    // FILES, by the board's own reading of the card: both captures in the handheld's folder, the one being
    // written marked so and not to be deleted, the finished one deleted when asked.
    {namespace cf=lookout::manager::cardfiles;using F=lookout::FilesApp;
     const char* root="build/manager-capture-app/card";
     const auto openNow=[&](const char* page){return mc::writingNow(b.file,page);};
     const auto find=[](const F::Entry* list,std::size_t count,const char* name)->const F::Entry* {
         for(std::size_t i=0;i<count;++i)if(!std::strcmp(list[i].name,name))return list+i;
         return nullptr;
     };
     F::Entry list[F::most];F::Listing q;assert(mc::folderPage(q.folder,sizeof q.folder));
     auto got=cf::list(root,q,list,openNow);
     const F::Entry* done=find(list,got.count,"lookout_capture_000.pcap");const F::Entry* now=find(list,got.count,"lookout_capture_001.pcap");
     assert(got.read && got.total==2 && done && now && !done->open && now->open && !done->directory && done->bytes==24+37*(16+16+120));
     char page[mc::pathRoom];
     assert(mc::filePage(page,sizeof page,1) && !cf::removeFile(root,page,openNow));
     assert(mc::filePage(page,sizeof page,0) && cf::removeFile(root,page,openNow));
     got=cf::list(root,q,list,openNow);assert(got.read && got.total==1 && find(list,got.count,"lookout_capture_001.pcap"));}
    b.recording=false;b.shown(app);
    {const Words w=drawn(app,size);assert(w.has("IDLE") && w.has("CAP 001") && !b.run.on() && !b.run.closing());}
    // No card: the page says so, and START starts nothing.
    b.carded=false;b.shown(app);
    {const Words w=drawn(app,size);assert(w.has("NO CARD"));}
    app.perform(R::Record);b.turns(app,5);assert(!b.run.wanted() && !b.run.on());
    std::printf("manager capture pages: CAPTURE opens only once the capture is given; IDLE, CAPTURING, its frames, size, time, channel and file are the capture's own; "
                "REC CAPTURE off starts none and on starts and stops one with a recording; FILES lists both in the handheld's folder and keeps the one being written; NO CARD without one\n");
}
