// DRIVE's report on a board that follows a handheld's recording and keeps files of its own
// (src/manager_drive_report.h), and the page it is given to (src/drive_app.h with a way over it). Then the same page
// on a handheld, where the map is one of two pages and the channels the other (DriveApp::choice).
#include "arduino_names.h"
#include "lookout_app.h"
#include "manager_drive_report.h"
#include "map_cameras.h"
#include "manager_way.h"
#include "skateboard/runtime.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>
using lookout::manager::DriveCard;
using lookout::manager::DriveReporter;
using lookout::manager::DriveAsker;
using lookout::manager::Figures;
using Report=lookout::DriveReport;
namespace {
// A way that draws nothing: the page's other layout, as on the board.
struct NoWay final : lookout::DriveWay {
    void room(skateboard::Rect,int) override {}
    bool moved(uint32_t) override {return false;}
    void paint(skateboard::Painter&,const skateboard::Theme&) const override {}
    void addHits(skateboard::HitList&) const override {}
    bool act(skateboard::Action) override {return false;}
};
// A map of nowhere for the handheld's page: one plain square, everywhere.
struct Plain final : lookout::manager::Squares {
    std::vector<uint16_t> one=std::vector<uint16_t>(lookout::manager::squares::pixels,0x18E3);
    uint32_t zooms() const override {return 0x1FC00;}
    const char* credit() const override {return "(C) A MADE-UP MAP, NOT A PLACE";}
    void view() override {}
    const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return one.data();}
};
// What a page says, where, and at what size; and that none of it is cut or runs out of its box.
struct Said final : skateboard::Painter {
    struct Word {std::string text;skateboard::Rect box;int scale;};std::vector<Word> words;
    void fill(skateboard::Rect,uint16_t) override {}
    void pixels(int,int,const uint16_t*,int) override {}
    void text(skateboard::Rect r,const char* s,uint16_t,int scale) override {
        if(!s || !*s)return;
        const int at=skateboard::fitScale(r,s,scale);
        if(static_cast<int>(std::strlen(s))*6*at>r.w || r.h<7*at){std::printf("cut: %s in %dx%d\n",s,r.w,r.h);assert(false);}
        words.push_back({s,r,at});
    }
    const Word* find(const char* s) const {for(const auto& w:words)if(w.text==s)return &w;return nullptr;}
};
// A card with a list of cameras as mapped (src/manager_cameras.h): plate readers, and the other kinds in the second part.
struct Mapped {
    struct Place {double north,east;uint8_t kind;};
    std::vector<uint8_t> file;unsigned begins=0;bool pulled=false;
    bool begin() {++begins;return !pulled;}
    void end() {}
    bool read(uint64_t at,void* into,std::size_t bytes) {assert(at+bytes<=file.size());std::memcpy(into,file.data()+at,bytes);return !pulled;}
    lookout::manager::cameras::Header header;
    explicit Mapped(const std::vector<Place>& places):file(512) {
        namespace squares=lookout::manager::squares;
        const auto put=[&](uint32_t n) {for(int i=0;i<4;++i)file.push_back(static_cast<uint8_t>(n>>8*i));};
        std::size_t cells[2]{};unsigned many[4]{};
        for(int part=0;part<2;++part) {
            std::map<uint32_t,std::vector<std::pair<squares::Share,uint8_t>>> in;uint32_t first=0;
            for(const auto& c:places)if((c.kind!=1)==(part==1)){const auto at=squares::share(c.north,c.east);in[(at.y>>20)<<12|at.x>>20].push_back({at,c.kind});++many[c.kind];}
            cells[part]=in.size();while(file.size()%512)file.push_back(0);
            for(const auto& c:in){put(c.first);put(first);put(static_cast<uint32_t>(c.second.size()));first+=static_cast<uint32_t>(c.second.size());}
            while(file.size()%512)file.push_back(0);
            for(const auto& c:in)for(const auto& r:c.second){put(r.first.x);put(r.first.y);for(const int b:{int(r.second),0,255,255,255,255,255,0})file.push_back(static_cast<uint8_t>(b));}
        }
        char head[512];const int n=std::snprintf(head,sizeof head,"lookout-cameras=1\nsource-date=2026-12-20\narea=MADE-UP COUNTY\ncredit=(C) MADE-UP CONTRIBUTORS\ncells=%u\ncameras=%u\nother-cells=%u\npolice=%u\nunconfirmed=%u\n",
                                                 static_cast<unsigned>(cells[0]),many[1],static_cast<unsigned>(cells[1]),many[2],many[3]);
        std::fill(file.begin(),file.begin()+512,uint8_t{'\n'});std::copy(head,head+n,file.begin());
        const auto read=lookout::manager::cameras::parse(reinterpret_cast<const char*>(file.data()),512,file.size(),header);assert(read==lookout::manager::cameras::Read::Good);(void)read;
    }
};
struct NoGuard {void enter() {} void leave() {}};
bool apart(skateboard::Rect a,skateboard::Rect b) {const auto both=skateboard::intersect(a,b);return both.w<=0 || both.h<=0;}
bool same(skateboard::Rect a,skateboard::Rect b) {return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;}
bool within(skateboard::Rect a,skateboard::Rect room) {return a.x>=room.x && a.y>=room.y && a.x+a.w<=room.x+room.w && a.y+a.h<=room.y+room.h;}
DriveReporter::In heard(bool says,bool fixed=true,bool dated=true,int8_t card=1) {
    DriveReporter::In in;in.hand=true;in.says=says;in.fixed=fixed;in.dated=dated;in.card=card;in.cardNow=1;
    return in;
}
}
int main() {
    using skateboard::Rect;
    {   // The live states, in the handheld's own order of asking.
        DriveReporter r;DriveCard files;files.card=1;Figures::Shown shown;
        DriveReporter::In none;none.card=1;
        assert(r.step(none,files,shown).stage==Report::Unavailable && !r.owed());            // No handheld: nothing to follow.
        assert(r.step(heard(false),files,shown).stage==Report::Ready);
        auto asking=heard(false);asking.asking=asking.askingRecord=true;
        assert(r.step(asking,files,shown).stage==Report::Starting && !r.owed());
        assert(r.step(heard(true,false,false),files,shown).stage==Report::WaitFix && r.owed());   // It records with no fix: this board writes no row.
        assert(r.step(heard(true,true,false),files,shown).stage==Report::WaitDate);
        assert(r.step(heard(true,true,true,0),files,shown).stage==Report::WaitCard);
        assert(r.step(heard(true),files,shown).stage==Report::Collecting);                   // A card, and no file yet.
        files.open=true;files.folder=7;
        assert(r.step(heard(true),files,shown).stage==Report::Collecting);                   // The file, and nothing of it on the card.
        files.reached=true;shown={42,310,120,36};
        auto live=r.step(heard(true),files,shown);
        assert(live.stage==Report::Writing && live.elapsed==42 && live.metres==310 && live.wifiRows==120 && live.bleRows==36 && !live.dropped && live.card==1);
        files.lost=true;assert(r.step(heard(true),files,shown).stage==Report::Recovering);   // The card went from under it.
        files.lost=false;
        auto stop=heard(true);stop.asking=true;                                              // STOP here, not yet answered.
        assert(r.step(stop,files,shown).stage==Report::Finishing);
        // The handheld's word that it has stopped, this board's files still open, then closed: the finished drive.
        assert(r.step(heard(false),files,shown).stage==Report::Finishing && r.owed());
        files.open=false;files.closed=1;files.number=7;files.rows=files.track=true;
        auto done=r.step(heard(false),files,shown);
        assert(done.stage==Report::Saved && done.csv==1007 && done.track==1007 && done.uploadable && done.elapsed==42 && done.metres==310 && !r.owed());
        auto after=r.step(heard(false),files,shown);                                          // Told once; the figures stay (manager_figures.h).
        assert(after.stage==Report::Ready && after.csv==-1 && after.elapsed==42 && after.uploadable);
        auto pulled=heard(false);pulled.card=0;assert(!r.step(pulled,files,shown).uploadable);   // The card out: the page says CHECK CARD,
        auto other=heard(false);other.cardNow=2;assert(!r.step(other,files,shown).uploadable);   // and of another card, or the same one put back,
        files.card=2;assert(r.step(other,files,shown).uploadable);                                // until the drive was found on it (saved_card.h).
        files.closed=2;files.number=8;files.card=3;other.cardNow=3;assert(!r.step(other,files,shown).uploadable);   // A later drive's card says nothing of this one.
    }
    {   // SCAN PLAN in force goes to the page at every stage: not known until it is said, then as said, the
        // drive's own BALANCE marked as the drive's.
        DriveReporter r;DriveCard files;files.card=1;
        auto told=r.step(heard(false),files,{});
        assert(told.pace==255 && !told.paceAuto);
        auto in=heard(false);in.pace=lookout::wifidwell::Linger;
        told=r.step(in,files,{});assert(told.stage==Report::Ready && told.pace==lookout::wifidwell::Linger && !told.paceAuto);
        in=heard(true);in.pace=lookout::wifidwell::Balance;in.paceAuto=true;files.open=files.reached=true;
        told=r.step(in,files,{});assert(told.stage==Report::Writing && told.pace==lookout::wifidwell::Balance && told.paceAuto);
        in.says=false;files.open=false;files.closed=1;files.rows=files.track=true;in.pace=lookout::wifidwell::Linger;in.paceAuto=false;
        told=r.step(in,files,{});assert(told.stage==Report::Saved && told.pace==lookout::wifidwell::Linger && !told.paceAuto);
        DriveReporter::In none;none.pace=lookout::wifidwell::Custom;
        told=r.step(none,files,{});assert(told.stage==Report::Unavailable && told.pace==lookout::wifidwell::Custom);
    }
    {   // What was lost makes it a drive with gaps: counted from the drive's beginning, not from power on.
        DriveReporter r;DriveCard files;files.card=1;files.rowsLost=40;files.pointsLost=3;files.closed=5;
        r.step(heard(true),files,{});files.open=files.reached=true;
        assert(!r.step(heard(true),files,{}).dropped);
        files.rowsLost=44;auto live=r.step(heard(true),files,{});assert(live.dropped==4 && !live.trackDropped && live.stage==Report::Writing);
        files.open=false;files.closed=6;files.number=12;files.rows=files.track=true;
        auto done=r.step(heard(false),files,{});assert(done.stage==Report::Partial && done.csv==1012 && done.dropped==4);
        // A track point lost, and nothing else.
        r.step(heard(true),files,{});files.pointsLost=4;files.closed=7;files.number=13;
        done=r.step(heard(false),files,{});assert(done.stage==Report::Partial && done.trackDropped==1 && !done.dropped && done.track==1013);
        // Rows and no track (no place was said with a fix): a file is missing.
        r.step(heard(true),files,{});files.closed=8;files.number=14;files.track=false;
        done=r.step(heard(false),files,{});assert(done.stage==Report::Partial && done.csv==1014 && done.track==-1);
    }
    {   // No card: the handheld's drive is followed and nothing is saved here.
        DriveReporter r;DriveCard files;
        assert(r.step(heard(true,true,true,0),files,{}).stage==Report::WaitCard);
        auto done=r.step(heard(false,true,true,0),files,{});assert(done.stage==Report::Empty && done.csv==-1 && done.track==-1 && !done.uploadable);
        // A file opened and closed with no byte on the card is no saved file either.
        files.card=1;r.step(heard(true),files,{});files.closed=1;files.number=3;
        done=r.step(heard(false),files,{});assert(done.stage==Report::Empty);
        // A drive from before does not lend this one its numbers: nothing was closed since this one began.
        files.rows=files.track=true;r.step(heard(true),files,{});
        done=r.step(heard(false),files,{});assert(done.stage==Report::Empty);
    }
    {   // The handheld gone quiet with this board's files open: not finished, and one drive still if it comes back.
        DriveReporter r;DriveCard files;files.card=1;
        r.step(heard(true),files,{});files.open=files.reached=true;files.folder=4;r.step(heard(true),files,{});
        DriveReporter::In quiet;quiet.card=1;quiet.cardNow=1;quiet.says=true;                 // Its last word was that it records.
        assert(r.step(quiet,files,{}).stage==Report::Unavailable && r.owed());
        assert(r.step(heard(true),files,{}).stage==Report::Writing && r.owed());             // Back: the same drive.
        assert(r.step(quiet,files,{}).stage==Report::Unavailable);
        files.open=false;files.closed=1;files.number=4;files.rows=files.track=true;           // Thirty seconds on the files are closed.
        auto done=r.step(quiet,files,{});assert(done.stage==Report::Saved && done.csv==1004 && !r.owed());
        assert(r.step(quiet,files,{}).stage==Report::Unavailable);
    }
    {   // The card out and back under one recording: two folders, one drive on the page, the last folder and the gap.
        DriveReporter r;DriveCard files;files.card=1;Figures f;
        auto shown=f.step(1000,true,false,0,0,0,-1);r.step(heard(true),files,shown);
        files.open=files.reached=true;files.folder=20;files.metres=900;
        shown=f.step(61000,true,true,900,500,80,20);assert(shown.metres==900 && r.step(heard(true),files,shown).stage==Report::Writing);
        files.open=false;files.reached=false;files.lost=true;files.closed=1;files.number=20;files.rows=true;files.track=true;files.rowsLost=31;
        shown=f.step(62000,true,false,900,500,80,20);
        auto gone=heard(true,true,true,0);assert(r.step(gone,files,shown).stage==Report::Recovering && shown.metres==900);
        files.open=true;files.lost=false;files.folder=21;files.metres=0;files.card=2;        // Back in: a second folder, its track from nothing.
        shown=f.step(80000,true,true,0,520,82,21);assert(shown.metres==900 && shown.seconds==79);
        auto back=heard(true);back.cardNow=2;assert(r.step(back,files,shown).stage==Report::Collecting);
        files.reached=true;files.metres=250;shown=f.step(100000,true,true,250,700,90,21);assert(shown.metres==1150);
        files.open=false;files.closed=2;files.number=21;
        auto stopped=heard(false);stopped.cardNow=2;
        shown=f.step(101000,false,false,250,700,90,21);
        auto done=r.step(stopped,files,shown);
        assert(done.stage==Report::Partial && done.csv==1021 && done.dropped==31 && done.metres==1150 && done.wifiRows==700 && done.uploadable);
        shown=f.step(400000,false,false,250,700,90,21);assert(shown.metres==1150 && shown.seconds==99);   // Kept until the next drive.
        shown=f.step(401000,true,false,250,700,90,21);assert(!shown.metres && !shown.seconds);
        // The time stands while nothing is heard and the files wait, and takes the quiet in when the handheld is back.
        Figures q;q.step(0,true,true,0,0,0,1);auto s=q.step(20000,true,true,0,0,0,1);assert(s.seconds==20);
        s=q.step(35000,true,true,0,0,0,1,false);assert(s.seconds==20);
        s=q.step(40000,true,true,0,0,0,1,true);assert(s.seconds==40);
    }
    // The page, as the board gives it: a way over it, nothing to send a drive over.
    for(const skateboard::Size size:{skateboard::Size{800,480},skateboard::Size{480,320}}) {
        using K=lookout::LookoutApp;using D=lookout::DriveApp;
        skateboard::Input input;K app(input,size,{});assert(app.valid());
        NoWay way;app.driveWay(&way);app.driveSends(false);app.files().enableFolders();
        DriveAsker asker(9);DriveReporter reporter;DriveCard files;files.card=1;Figures figures;
        uint32_t now=1000;bool hand=true,says=false;
        // A turn of the board's loop, as pages::step makes it.
        const auto turn=[&] {
            now+=1000;app.tick(now);
            while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);
            const auto ask=asker.step(app.recording(),hand,says,now);
            lookout::manager::follow(app,ask,reporter);
            DriveReporter::In in;in.hand=hand;in.says=says;in.asking=asker.pending();in.askingRecord=asker.pendingRecord();in.waiting=app.drive().waitingForFinish();
            in.fixed=in.dated=hand;in.card=1;in.cardNow=1;
            const bool saying=hand && says,underway=saying || (reporter.owed() && files.open);
            app.driveReport(reporter.step(in,files,figures.step(now,underway,files.open,files.metres,0,0,files.folder,saying)));
        };
        const auto find=[&](skateboard::Action wanted) {
            skateboard::Rect box{};
            for(int y=0;y<size.height;y+=2)for(int x=0;x<size.width;x+=2)if(app.hits(size).at({x,y})==wanted) {
                if(!box.w)box={x,y,1,1};
                box.w=std::max(box.w,x-box.x+1);box.h=y-box.y+1;
            }
            return box;
        };
        const auto tap=[&](skateboard::Rect r) {
            const skateboard::Point at{r.x+r.w/2,r.y+r.h/2};const auto g=input.generation();
            for(const auto phase:{skateboard::PointerPhase::Down,skateboard::PointerPhase::Up})if(const auto did=app.dispatch({phase,at,g},true))app.perform(did);
        };
        app.perform(K::BarDrive);turn();
        assert(app.child()==K::Drive && app.drive().page()==D::Live && app.drive().live().stage==Report::Ready && find(D::Primary).w);
        // START here: asked of the handheld, which then says it records; this board's files open and fill.
        tap(find(D::Primary));assert(app.recording());turn();assert(app.drive().live().stage==Report::Starting);
        says=true;turn();assert(app.drive().live().stage==Report::Collecting && reporter.owed());
        files.open=files.reached=true;files.folder=7;files.metres=120;turn();turn();
        assert(app.drive().live().stage==Report::Writing && app.drive().live().metres==120 && find(D::Primary).w);
        // The handheld stops by its own button: the page waits for this board's files, with nothing to tap for a drive.
        says=false;turn();
        assert(!app.recording() && app.drive().waitingForFinish() && app.drive().live().stage==Report::Finishing && !find(D::Primary).w && !app.drive().canStart());
        files.open=false;files.closed=1;files.number=7;files.rows=files.track=true;turn();
        // The finished drive's page: its figures, START DRIVE, no SEND, and its word opens its folder in FILES.
        assert(app.drive().page()==D::Saved && app.drive().csv()==1007 && app.drive().track()==1007 && !app.drive().waitingForFinish());
        assert(app.drive().canStart() && find(D::Primary).w && !app.drive().canUpload() && !find(lookout::SectionApp::ButtonA).w);
        turn();turn();assert(app.drive().page()==D::Saved && app.drive().live().metres==120);   // It stays, with the figures.
        {   // The release build, which sends: SEND on the page, asked first in this board's own words, and that drive's file is what FILES is asked to send.
            app.managerBoard();app.driveSends(true,true);
            lookout::FilesApp::Uploads up;up.state=lookout::FilesApp::Uploads::Idle;up.network=true;up.stays=true;app.filesUploads(up);turn();
            assert(app.drive().canUpload() && find(lookout::SectionApp::ButtonA).w);
            tap(find(lookout::SectionApp::ButtonA));assert(app.drive().page()==D::Upload);
            struct Words final:skateboard::Painter {bool stays=false,restarts=false;void fill(skateboard::Rect,uint16_t) override {}
                void text(skateboard::Rect,const char* t,uint16_t,int) override {if(t){stays=stays || !std::strcmp(t,"NODE LINK PAUSES.");restarts=restarts || std::strstr(t,"RESTARTS");}}} words;
            app.paint(words,size,app.theme());assert(words.stays && !words.restarts);
            const auto asked=app.files().wantsUpload();app.perform(lookout::SectionApp::Yes);
            assert(app.child()==K::Files && app.files().wantsUpload()==asked+1 && !std::strcmp(app.files().uploadFile(),"lookout_wardrive_1007.csv"));
            app.driveSends(false);app.perform(K::BarDrive);assert(app.drive().page()==D::Saved && !app.drive().canUpload());
        }
        const auto word=find(D::OpenSavedFiles);assert(word.w && word.h);
        tap(word);assert(app.child()==K::Files && !std::strcmp(app.files().listing().folder,"/Lookout/Drives/Drive 007"));
        app.perform(K::BarDrive);assert(app.child()==K::Drive && app.drive().page()==D::Saved);
        // START DRIVE from there: the next drive, and the page is live again.
        tap(find(D::Primary));assert(app.recording() && app.drive().page()==D::Live);
        says=true;turn();files.open=true;files.reached=true;files.folder=8;files.metres=0;turn();
        assert(app.drive().live().stage==Report::Writing && !app.drive().live().metres);
        // STOP here: asked, answered, and the drive told with what it lost.
        tap(find(D::Primary));assert(app.drive().page()==D::Stop);app.perform(lookout::SectionApp::Yes);
        assert(!app.recording() && app.drive().waitingForFinish());
        turn();assert(app.drive().live().stage==Report::Finishing && asker.pending());
        says=false;files.rowsLost=5;turn();assert(app.drive().waitingForFinish());
        files.open=false;files.closed=2;files.number=8;turn();
        assert(app.drive().page()==D::Saved && app.drive().csv()==1008 && app.drive().live().stage==Report::Ready);
        // START and then STOP before the handheld has answered: nothing was begun, and the page is not left waiting.
        tap(find(D::Primary));assert(app.recording());
        app.perform(K::BarHome);app.perform(K::HomeDrive);assert(app.drive().page()==D::Stop);app.perform(lookout::SectionApp::Yes);
        assert(app.drive().waitingForFinish());
        turn();assert(!app.drive().waitingForFinish() && app.drive().page()==D::Saved && app.drive().csv()==-1 && app.drive().canStart() && !find(D::OpenSavedFiles).w);
        // The handheld gone quiet in a drive: said so, the drive kept, and live again when it is back.
        tap(find(D::Primary));says=true;turn();files.open=true;files.folder=9;turn();
        hand=false;turn();assert(app.drive().live().stage==Report::Unavailable && app.drive().waitingForFinish() && reporter.owed());
        hand=true;turn();assert(app.recording() && app.drive().live().stage==Report::Writing && !app.drive().waitingForFinish());
    }
    // A saved drive's TRACK over the same squares as DRIVE's way: the squares are one page's at a time, and the page
    // lies on the plain ground where there is no map of it.
    for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}}) {
        namespace recon=lookout::recon;using K=lookout::LookoutApp;using F=lookout::FilesApp;using Way=lookout::manager::Way;namespace squares=lookout::manager::squares;
        struct Held final : lookout::manager::Squares {        // As the handheld's picture: it draws itself, and says which part was asked for last.
            uint32_t has=1u<<12|1u<<14|1u<<16;double southOf=90;bool some=true,more=false;int wants=0;uint8_t zoom=0;int64_t left=0,top=0;mutable int drew=0;
            uint32_t zooms() const override {return has;}
            uint32_t zoomsAt(squares::Share at) const override {return at.y>=squares::share(southOf,0).y?has:0;}
            const char* credit() const override {return "(C) SOMEBODY'S MAP OF NOWHERE AT ALL";}
            void view() override {}
            const uint16_t* square(uint8_t,uint32_t,uint32_t) override {assert(false);return nullptr;}
            bool draws() const override {return true;}
            bool want(uint8_t z,int64_t l,int64_t t,int,int) override {++wants;zoom=z;left=l;top=t;return some;}
            void draw(skateboard::Painter&,skateboard::Rect,skateboard::Rect,uint8_t z,int64_t l,int64_t t) const override {assert(z==zoom && l==left && t==top);++drew;}
            bool came(uint32_t) override {const bool was=more;more=false;return was;}
        } held;
        const recon::WatchEntry makers[]={{{0x02,0x00,0x5e},"TEST CAMERA",24,recon::watchAlert}};
        recon::Watchlist list;list.entries=makers;list.count=1;lookout::LookoutFeeds feeds{};feeds.watchlist=&list;
        skateboard::Input input;auto made=std::make_unique<K>(input,size,feeds);K& app=*made;assert(app.valid());
        if(size.height>size.width){lookout::SettingsApp::Values v;v.portrait=true;app.loadSettings(v);}
        uint32_t now=1000;
        const auto said=[&] {Said s;app.paint(s,size,app.theme());return s;};
        const auto turn=[&] {const bool drawn=app.tick(now+=1000);while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);return drawn;};
        auto live=std::make_unique<lookout::drives::Route>(),saved=std::make_unique<lookout::drives::Route>();live->clear();saved->clear();
        for(int i=0;i<40;++i)live->point(0.5+i*0.0001,0.5+i*0.0002,false);
        for(int i=0;i<60;++i)saved->point(0.7+i*0.0001,0.7+i*0.0003,false);
        const uint8_t one[6]={2,0,0x5e,0,0,1},two[6]={2,0,0x5e,0,0,2};
        const lookout::drives::Heard a{one,false,"",recon::noCompany},b{two,false,"",recon::noCompany};
        saved->heard(a,1,0.7030,0.7090,-50,"21:57:34");saved->heard(b,1,0.7065,0.7178,-60,"21:58:34");   // The second past the way's end.
        auto kept=std::make_unique<Way>();Way& way=*kept;way.from(live.get(),&held);way.follow(true);
        auto drawing=std::make_unique<lookout::manager::MapTrail>();
        app.driveMap(&way);app.driveMapThere(true);app.trackMap(drawing.get(),&held);
        app.perform(K::BarDrive);turn();assert(way.mapped() && held.zoom==16 && !app.trackMapShown());
        const auto liveLeft=held.left;
        // FILES, a drive, its TRACK. While it is read the way grows on the plain ground and DRIVE's way keeps the squares.
        app.files().enableFolders();app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+2);app.files().openRecordings();
        const F::Entry folder{"Drive 003",0,false,0,true};app.filesList(&folder,1,1,0,true);app.perform(F::RowBase);
        assert(app.driveWanted()==3 && app.driveReading());
        F::DriveFacts facts;facts.state=F::DriveFacts::Reading;facts.route=saved.get();app.filesDrive(facts);app.perform(F::ButtonB);turn();
        const auto& track=app.files().trackPage();
        assert(app.files().page()==F::Track && track.drawn() && !track.mapped() && !app.trackMapShown() && app.driveReading() && said().find("NORTH UP"));
        // Read through: on the map at the next turn, whole, with the alerts and the flag, and whose map it is.
        facts.state=F::DriveFacts::Ready;facts.whole=true;app.filesDrive(facts);
        assert(!track.mapped());assert(turn() && track.mapped() && app.trackMapShown() && !app.driveReading());
        const auto inside=[&] {
            const auto room=lookout::TrackPage::room(app.files().contentSize());
            for(std::size_t i=0;i<track.groupCount();++i){const auto r=track.groupRect(i);assert(r.x>=room.x && r.y>=room.y && r.x+r.w<=room.x+room.w && r.y+r.h<=room.y+room.h);}
        };
        const auto asked=[&](double north,double east,std::size_t i) {   // A mark stands where the map says its place is.
            const auto at=squares::share(north,east);const auto room=lookout::TrackPage::room(app.files().contentSize());
            assert(track.group(i).x==room.x+squares::pixel(at.x,held.zoom)-held.left && track.group(i).y==room.y+squares::pixel(at.y,held.zoom)-held.top);
        };
        assert(track.groupCount()==2 && drawing->end()==lookout::manager::MapTrail::End::Flag && drawing->startShown());inside();asked(0.7030,0.7090,0);asked(0.7065,0.7178,1);
        {held.drew=0;const auto s=said();assert(held.drew && s.find("(C) SOMEBODY'S MAP OF NOWHERE AT ALL") && !s.find("NORTH UP") && s.find("LIST"));}
        // DRIVE's way asks for nothing meanwhile, though the board goes on; more of the map come is drawn again.
        const int before=held.wants;live->point(0.6,0.6,false);way.changed();turn();assert(held.wants==before);
        held.more=true;assert(turn() && held.wants==before+1 && track.mapped());
        // A mark's own page, or the list of them, keeps the squares: back on the map at once, with no plain page between.
        for(const skateboard::Action to:{skateboard::Action{lookout::TrackPage::MarkBase},skateboard::Action{F::Primary}}) {
            app.perform(to);assert(app.files().page()==(to==F::Primary?F::Marks:F::Mark));turn();assert(app.trackMapShown() && !app.driveReading());
            app.perform(F::Navigate);assert(track.mapped());held.drew=0;said();assert(held.drew);turn();assert(app.trackMapShown() && track.mapped());
        }
        // To DRIVE: drawn at once it has only its ground, never the other's squares; a turn later its own part of the map.
        app.perform(K::BarDrive);held.drew=0;said();assert(!held.drew);
        turn();assert(!app.trackMapShown() && way.mapped() && held.left!=liveLeft);held.drew=0;said();assert(held.drew);
        // The squares taken away while TRACK is open: on the plain ground at once, and on the map again with them.
        app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+2);
        if(app.files().page()!=F::Track){app.files().openRecordings();app.filesList(&folder,1,1,0,true);app.perform(F::RowBase);app.filesDrive(facts);app.perform(F::ButtonB);}
        turn();assert(track.mapped());
        app.trackMap(drawing.get(),nullptr);assert(!track.mapped() && track.drawn() && track.groupCount()==2 && said().find("NORTH UP"));inside();turn();assert(!track.mapped());
        app.trackMap(drawing.get(),&held);assert(turn() && track.mapped());
        // No map there, one that holds only the drive's beginning, no zoom that takes the whole of it, and nothing driven.
        const auto again=[&] {app.trackMap(drawing.get(),&held);turn();return track.mapped();};
        held.has=0;assert(!again() && track.drawn() && said().find("NORTH UP"));
        held.has=1u<<12|1u<<14;held.southOf=0.7001;assert(again());held.southOf=0.6;assert(!again());held.southOf=90;
        held.some=false;assert(!again() && track.drawn());held.some=true;
        held.has=1u<<18;assert(!again() && track.drawn());held.has=1u<<12|1u<<14|1u<<16;assert(again());
        facts.route=nullptr;app.filesDrive(facts);turn();assert(!track.mapped() && !track.drawn() && !app.trackMapShown());
        // The card gone: said, with nothing of the map left.
        facts.route=saved.get();app.filesDrive(facts);turn();assert(track.mapped());
        F::DriveFacts none;none.state=F::DriveFacts::NoCard;app.filesDrive(none);assert(!track.drawn());turn();assert(!app.trackMapShown() && said().find("NO CARD"));
    }
    // Cameras as mapped on a saved drive's map: DRIVE's marks by DRIVE's rules, out of the one room DRIVE has them from. On the
    // handheld the card's task reads them; on the 4.3" board the page's own loop.
    for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}}) {
        namespace manager=lookout::manager;namespace recon=lookout::recon;namespace squares=manager::squares;using K=lookout::LookoutApp;using F=lookout::FilesApp;using C=manager::MappedCamera;
        struct Ground final : manager::Squares {              // One dark square, everywhere, at the zooms given.
            std::vector<uint16_t> one=std::vector<uint16_t>(squares::pixels,0x10A2);uint32_t has=1u<<14;
            uint32_t zooms() const override {return has;}
            const char* credit() const override {return "(C) SOMEBODY'S MAP OF NOWHERE AT ALL";}
            void view() override {}
            const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return one.data();}
        } ground;
        // Round the saved drive: a reader by itself, one where something was told, a police camera, one on a reader's pole and a spot. Round DRIVE's place: one of each of two.
        const std::vector<Mapped::Place> places={{0.7020,0.7030,1},{0.7030,0.7090,1},{0.7050,0.7060,1},{0.7050,0.7060,2},{0.7010,0.7130,2},{0.7052,0.7120,3},{0.5010,0.5060,1},{0.5020,0.5040,2}};
        Mapped card(places);const bool hand=size.width!=800;
        std::vector<C> memory(2*1024);std::vector<uint8_t> block(512);
        manager::CameraRelay<NoGuard,Mapped> relay(card,memory.data(),1024,block.data());manager::CameraCache<Mapped> cache(card,memory.data(),2048,block.data());
        auto& list=hand?static_cast<manager::MappedCameras&>(relay):static_cast<manager::MappedCameras&>(cache);
        const auto told=[&](const manager::cameras::Header& h) {if(hand)relay.card(h);else cache.card(h);};
        const recon::WatchEntry makers[]={{{0x02,0x00,0x5e},"TEST CAMERA",24,recon::watchAlert}};
        recon::Watchlist watch;watch.entries=makers;watch.count=1;lookout::LookoutFeeds feeds{};feeds.watchlist=&watch;
        skateboard::Input input;auto made=std::make_unique<K>(input,size,feeds);K& app=*made;assert(app.valid());
        if(size.height>size.width){lookout::SettingsApp::Values v;v.portrait=true;app.loadSettings(v);}
        uint32_t now=1000;
        const auto turn=[&] {const bool drawn=app.tick(now+=1000);while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);return drawn;};
        const auto service=[&] {return hand && relay.serve(now);};       // The card's own task, after every writer.
        const auto settled=[&](int turns=10) {while(turns--){turn();service();}turn();};   // Until what the marks are has been said, and more.
        const auto said=[&] {Said s;app.paint(s,size,app.theme());return s;};
        const auto glass=[&] {std::vector<uint16_t> all(static_cast<std::size_t>(size.width)*size.height);skateboard::RasterPainter p(all.data(),size.width,0,size.height);app.paint(p,size,app.theme());return all;};
        auto live=std::make_unique<lookout::drives::Route>(),saved=std::make_unique<lookout::drives::Route>();live->clear();saved->clear();
        for(int i=0;i<40;++i)live->point(0.5+i*0.0001,0.5+i*0.0002,false);
        for(int i=0;i<60;++i)saved->point(0.7+i*0.0001,0.7+i*0.0003,false);
        const uint8_t one[6]={2,0,0x5e,0,0,1};saved->heard({one,false,"",recon::noCompany},1,0.7030,0.7090,-50,"21:57:34");
        auto kept=std::make_unique<manager::Way>();auto& way=*kept;way.from(live.get(),&ground);way.cameras(&list);
        auto drawing=std::make_unique<manager::MapTrail>();const auto& track=app.files().trackPage();
        const auto open=[&] {
            app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+2);if(app.files().page()==F::Track)return;
            app.files().enableFolders();app.files().openRecordings();const F::Entry folder{"Drive 003",0,false,0,true};app.filesList(&folder,1,1,0,true);app.perform(F::RowBase);
            F::DriveFacts facts;facts.state=F::DriveFacts::Ready;facts.whole=true;facts.route=saved.get();app.filesDrive(facts);app.perform(F::ButtonB);
        };
        // With no list given, and with one that has nothing in it (no file on the card, or not a good one): the page as it was, to the pixel.
        app.driveMap(&way);app.driveMapThere(true);app.trackMap(drawing.get(),&ground);open();settled();
        assert(app.trackMapShown() && track.mapped() && !drawing->markCount() && !card.begins);const auto bare=glass();const auto bareBox=track.groupRect(0);
        app.trackMap(drawing.get(),&ground,&list);settled();assert(track.mapped() && glass()==bare && !card.begins);
        // DRIVE's own marks first: its part of the list is what the room holds.
        told(card.header);way.changed();app.trackMap(drawing.get(),&ground,&list);app.perform(K::BarDrive);settled();
        const std::size_t liveMarks=way.map().markCount();assert(way.mapped() && way.map().zoom()==14 && liveMarks==2 && card.begins==1);
        // The saved drive's: all there are round it, each where the map says its place is, and what they are at the foot.
        const uint32_t posted=app.notices().posted();open();
        const auto drawnNow=turn();assert(drawnNow && track.mapped() && app.trackMapShown());
        if(hand){assert(card.begins==1 && !drawing->marked() && service() && card.begins==2);assert(turn());}   // Its map and way first, and the marks once the card's task has read them.
        settled();assert(card.begins==2 && !turn());          // Read once, and drawn once more: not again while nothing changes.
        const auto stands=[&](std::size_t mark,double north,double east) {int x=0,y=0;drawing->at(lookout::drives::Route::millionths(north),lookout::drives::Route::millionths(east),x,y);return std::abs(drawing->mark(mark).x-x)<=1 && std::abs(drawing->mark(mark).y-y)<=1;};
        const auto drawn=[&](double north,double east,uint8_t kind,bool police=false) {
            for(std::size_t i=0;i<drawing->markCount();++i)if(drawing->markKind(i)==kind && stands(i,north,east))return drawing->markWithPolice(i)==police;
            return false;
        };
        assert(drawing->zoom()==14 && drawing->markCount()==5 && drawn(0.7020,0.7030,C::PlateReader) && drawn(0.7030,0.7090,C::PlateReader) && drawn(0.7050,0.7060,C::PlateReader,true) && drawn(0.7010,0.7130,C::Police) && drawn(0.7052,0.7120,C::Unconfirmed));
        const auto footed=[&] {                               // The scale, whose map it is and what the marks are: each to be read, none over another.
            const auto s=said();const Said::Word* scale=nullptr;for(const auto& w:s.words)if(w.text.size()>3 && (w.text.substr(w.text.size()-3)==" mi" || w.text.substr(w.text.size()-3)==" ft"))scale=&w;
            const auto letters=[](const Said::Word& w) {const int high=7*w.scale;return Rect{w.box.x,w.box.y+(w.box.h-high)/2,w.box.w,high};};
            const auto* note=s.find("CAMERAS MAPPED 2026-12-20, ? UNCONFIRMED");const auto* credit=s.find("(C) SOMEBODY'S MAP OF NOWHERE AT ALL");
            const auto room=lookout::TrackPage::room(app.files().contentSize());
            return scale && note && credit && apart(letters(*scale),letters(*note)) && apart(letters(*credit),letters(*note)) && apart(letters(*scale),letters(*credit)) && within(letters(*note),room) && within(letters(*scale),room);
        };
        assert(footed());
        // What was told on the drive is on top, whole, with a mapped reader in its very place; and a tap there opens it.
        const auto marks=glass();const auto box=track.groupRect(0);assert(track.groupCount()==1 && marks!=bare);
        assert(box.x==bareBox.x && box.y==bareBox.y && box.w==bareBox.w);   // And the drive is no smaller for the marks, nor moved.
        const auto pixel=[&](const std::vector<uint16_t>& of,skateboard::Rect r,int x,int y) {return of[static_cast<std::size_t>(r.y+y)*size.width+r.x+x];};
        assert(pixel(marks,box,1,1)==app.theme().danger);for(int y=-1;y<=box.h;++y)for(int x=-1;x<=box.w;++x)assert(pixel(marks,box,x,y)==pixel(bare,bareBox,x,y));
        for(const uint8_t text:{uint8_t(1),uint8_t(2),uint8_t(0)}){auto v=app.settings().values();v.textSize=text;app.loadSettings(v);settled(2);assert(track.mapped() && footed());}
        settled();assert(glass()==marks);
        // Nothing sounds, no bar comes and nothing is told of a camera under a drive that is over.
        assert(app.notices().posted()==posted && !app.mappedTones() && !app.alertsTold() && !app.warnsTold());
        // DRIVE's rules of zoom: at 12 the plate readers alone, said first, and then that the others are not there; further out none.
        ground.has=1u<<12;app.trackMap(drawing.get(),&ground,&list);settled(2);assert(said().find("PLATE READERS AS MAPPED 2026-12-20"));settled();
        assert(track.mapped() && drawing->zoom()==12 && drawing->markCount()>0 && drawing->kindsMarked()==1u<<C::PlateReader && said().find("POLICE/CITY CAMERAS NOT SHOWN SO FAR OUT"));
        // What they are is said for its whole time on TRACK itself: a look at the list of what was told, or at one of its own page, takes none of it.
        for(const skateboard::Action to:{skateboard::Action{F::Primary},skateboard::Action{lookout::TrackPage::MarkBase}}) {
            app.trackMap(drawing.get(),&ground,&list);settled(2);assert(said().find("PLATE READERS AS MAPPED 2026-12-20"));
            app.perform(to);assert(app.files().page()==(to==F::Primary?F::Marks:F::Mark));settled(8);app.perform(F::Navigate);assert(app.files().page()==F::Track);
            settled(4);assert(said().find("PLATE READERS AS MAPPED 2026-12-20"));settled(2);assert(said().find("POLICE/CITY CAMERAS NOT SHOWN SO FAR OUT"));
        }
        // Nor does a wait for the card, which may stand back for a recording longer than that: the time begins when a mark is there.
        if(hand) {
            told(card.header);app.trackMap(drawing.get(),&ground,&list);for(int i=0;i<9;++i)turn();
            assert(track.mapped() && !drawing->marked() && service() && turn() && drawing->marked());
            settled(4);assert(said().find("PLATE READERS AS MAPPED 2026-12-20"));settled(2);assert(said().find("POLICE/CITY CAMERAS NOT SHOWN SO FAR OUT"));
        }
        ground.has=1u<<11;app.trackMap(drawing.get(),&ground,&list);settled();assert(track.mapped() && !drawing->markCount() && said().find("CAMERAS NOT SHOWN THIS FAR OUT"));
        ground.has=1u<<14;app.trackMap(drawing.get(),&ground,&list);settled();assert(glass()==marks);
        // Back on DRIVE the room is DRIVE's again, and on TRACK once more it is the saved drive's.
        app.perform(K::BarDrive);settled();assert(way.map().markCount()==liveMarks && !app.trackMapShown());open();settled();assert(glass()==marks);
        // A card that will not be read: the map and the way stay, and the page says that some are missing. Asked again, they are there.
        told(card.header);card.pulled=true;app.trackMap(drawing.get(),&ground,&list);settled();
        assert(track.mapped() && !drawing->markCount() && said().find("SOME CAMERAS NOT SHOWN"));card.pulled=false;settled(90);assert(glass()==marks);
        // CLOSER: from where only some are marked, or none, to where all kinds are, and the words at the foot are of what is shown each time; and WHOLE has its own words back at once.
        struct Far {uint32_t has;uint8_t whole;const char* words;};
        for(const Far f:{Far{1u<<12|1u<<16,12,"POLICE/CITY CAMERAS NOT SHOWN SO FAR OUT"},Far{1u<<11|1u<<16,11,"CAMERAS NOT SHOWN THIS FAR OUT"}}) {
            ground.has=f.has;app.trackMap(drawing.get(),&ground,&list);settled();const auto far=glass();
            assert(track.mapped() && drawing->zoom()==f.whole && said().find(f.words));
            app.perform(lookout::TrackPage::Closer);settled(3);                          // Round the match, on the reader there.
            const auto s=said();bool mapped=false,missing=false;for(const auto& w:s.words){mapped|=w.text.find("MAPPED 2026-12-20")!=std::string::npos;missing|=w.text.find("NOT SHOWN")!=std::string::npos;}
            assert(track.closer() && drawing->zoom()==16 && drawing->kindsMarked()>>C::PlateReader&1 && mapped && !missing);
            app.perform(lookout::TrackPage::Closer);settled(3);assert(!track.closer() && drawing->zoom()==f.whole && said().find(f.words) && glass()==far);
        }
        ground.has=1u<<14;app.trackMap(drawing.get(),&ground,&list);settled();assert(glass()==marks);
        // The squares given back, as while another drive is read: the plain ground, and nothing asked of the list.
        const unsigned begins=card.begins;app.trackMap(drawing.get(),nullptr);way.cameras(nullptr);way.from(live.get(),nullptr);settled();assert(!track.mapped() && track.drawn() && said().find("NORTH UP") && card.begins==begins);
    }
    // CLOSER on a saved drive's map: by a finger where it would land, at every size and text size, on squares that draw themselves
    // as the handheld's do and on squares handed over as the 4.3" board's are.
    for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}})for(uint8_t text=0;text<3;++text) {
        namespace manager=lookout::manager;namespace recon=lookout::recon;namespace squares=manager::squares;using K=lookout::LookoutApp;using F=lookout::FilesApp;using T=lookout::TrackPage;using Way=manager::Way;
        using Share=squares::Share;
        struct Ground final : manager::Squares {
            std::vector<uint16_t> one[2]={std::vector<uint16_t>(squares::pixels,0x10A2),std::vector<uint16_t>(squares::pixels,0x1082)};
            uint32_t has=0x1FC00;std::array<double,4> of{-90,-180,90,180};bool draw_=false,some=true;   // The zooms there are, and what of the world: south, west, north and east.
            uint32_t zooms() const override {return has;}
            uint32_t zoomsAt(Share at) const override {const auto a=squares::share(of[2],of[1]),b=squares::share(of[0],of[3]);return at.x>=a.x && at.x<=b.x && at.y>=a.y && at.y<=b.y?has:0;}
            const char* credit() const override {return "(C) SOMEBODY'S MAP OF NOWHERE AT ALL";}
            const char* creditAt(Share at) const override {return zoomsAt(at)?credit():"";}
            void view() override {}
            const uint16_t* square(uint8_t,uint32_t c,uint32_t r) override {return some?one[(c^r)&1].data():nullptr;}
            bool draws() const override {return draw_;}
            bool want(uint8_t,int64_t,int64_t,int,int) override {return some;}
            void draw(skateboard::Painter& p,skateboard::Rect,skateboard::Rect strip,uint8_t,int64_t,int64_t) const override {p.fill(strip,0x10A2);}
        } ground;
        ground.draw_=size.width!=800;
        const recon::WatchEntry makers[]={{{0x02,0x00,0x5e},"TEST CAMERA",24,recon::watchAlert}};
        recon::Watchlist watch;watch.entries=makers;watch.count=1;lookout::LookoutFeeds feeds{};feeds.watchlist=&watch;
        skateboard::Input input;auto made=std::make_unique<K>(input,size,feeds);K& app=*made;assert(app.valid());
        {lookout::SettingsApp::Values v;v.portrait=size.height>size.width;v.textSize=text;app.loadSettings(v);}
        uint32_t now=1000;
        const auto turn=[&](int turns=1) {while(turns--){app.tick(now+=1000);while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);}};
        const auto said=[&] {Said s;app.paint(s,size,app.theme());return s;};
        const auto glass=[&] {std::vector<uint16_t> all(static_cast<std::size_t>(size.width)*size.height);skateboard::RasterPainter p(all.data(),size.width,0,size.height);app.paint(p,size,app.theme());return all;};
        // Where the page stands on the glass, and what is there to touch.
        const auto find=[&](skateboard::Action wanted) {
            Rect box{};const auto hits=app.hits(size);
            for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(hits.at({x,y})==wanted) {
                if(!box.w)box={x,y,1,1};
                const int right=std::max(box.x+box.w,x+1);box.x=std::min(box.x,x);box.w=right-box.x;box.h=y-box.y+1;
            }
            return box;
        };
        const auto finger=[&](skateboard::Point down,skateboard::Point up) {
            const auto g=input.generation();
            for(const auto& e:{skateboard::PointerEvent{skateboard::PointerPhase::Down,down,g},skateboard::PointerEvent{skateboard::PointerPhase::Move,up,g},skateboard::PointerEvent{skateboard::PointerPhase::Up,up,g}})
                if(const auto did=app.dispatch(e,true))app.perform(did);
        };
        const auto touch=[&](skateboard::Point at) {finger(at,at);};
        const auto tap=[&](skateboard::Action what) {const Rect r=find(what);assert(r.w);touch({r.x+r.w/2,r.y+r.h/2});};
        auto route=std::make_unique<lookout::drives::Route>(),live=std::make_unique<lookout::drives::Route>();live->clear();for(int i=0;i<40;++i)live->point(0.5+i*0.0001,0.5+i*0.0002,false);
        auto drawing=std::make_unique<manager::MapTrail>();const auto& track=app.files().trackPage();
        uint8_t matches=0;
        const auto match=[&](double north,double east) {const uint8_t a[6]={2,0,0x5e,0,0,++matches};route->heard({a,false,"",recon::noCompany},1,north,east,-50,"21:57:34");};
        const auto drove=[&](std::initializer_list<std::array<double,2>> turns,int steps=40) {   // North and east of each turn, and so many places between.
            route->clear();matches=0;const std::array<double,2>* was=nullptr;
            for(const auto& t:turns){if(was)for(int i=1;i<=steps;++i)route->point((*was)[0]+(t[0]-(*was)[0])*i/steps,(*was)[1]+(t[1]-(*was)[1])*i/steps,false);else route->point(t[0],t[1],false);was=&t;}
        };
        const F::Entry folder{"Drive 003",0,false,0,true};F::DriveFacts facts;facts.state=F::DriveFacts::Ready;facts.whole=true;facts.route=route.get();
        app.files().enableFolders();
        const auto open=[&] {                                 // The drive, afresh, from the list of them.
            app.trackMap(drawing.get(),&ground);app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+2);
            app.files().openRecordings();app.filesList(&folder,1,1,0,true);app.perform(F::RowBase);app.filesDrive(facts);app.perform(F::ButtonB);turn();
            assert(app.files().page()==F::Track);
        };
        // Either board's side of it: a drive's page away and back is a new asking, and so is a card put back on the 4.3" board. The files are
        // read again for it, and it says so before it has them: nothing yet, then a part of the way, then all of it.
        const auto readAgain=[&] {
            F::DriveFacts some;some.state=F::DriveFacts::Reading;app.filesDrive(some);turn();
            auto part=std::make_unique<lookout::drives::Route>(*route);part->pointCount=part->pointCount/2+1;part->last=part->points[part->pointCount-1];part->markCount=0;
            some.route=part.get();some.percent=40;app.filesDrive(some);turn();assert(!track.closer() && !find(T::Closer).w && said().find("READING THE DRIVE 40%"));
            app.filesDrive(facts);turn();
        };
        const auto elsewhere=[&](skateboard::Action page) {   // One of the header's own pages and back, with the boards' answer to it.
            assert(app.driveWanted()==3);app.perform(page);turn(2);assert(app.driveWanted()==-1 && !app.trackMapShown());
            app.perform(skateboard::exitAction);turn();assert(app.driveWanted()==3);readAgain();assert(app.files().page()==F::Track && app.trackMapShown());
        };
        const auto room=[&] {return T::room(app.files().contentSize());};
        const auto middle=[&] {const auto g=drawing->ground();return skateboard::Point{g.x+g.w/2,g.y+g.h/2};};
        const auto inMiddle=[&](double north,double east) {int x=0,y=0;drawing->at(squares::share(north,east),x,y);return std::abs(x-middle().x)<=1 && std::abs(y-middle().y)<=1;};
        const auto place=[&] {const auto m=middle();return drawing->placeAt(m.x,m.y);};
        const auto same=[&](Share a,Share b) {return a.x==b.x && a.y==b.y;};
        // DRIVE's own button, for the size of this one and where it stands.
        auto kept=std::make_unique<Way>();Way& way=*kept;way.from(live.get(),&ground);way.follow(true);
        app.driveMap(&way);app.driveMapThere(true);app.perform(K::BarDrive);turn();
        const Rect follow=lookout::overButton(T::room(app.files().contentSize()),app.theme().textScale);assert(follow.w>=skateboard::buttonWidths[0] && follow.h>=skateboard::buttonHeight);
        struct Under final : skateboard::Painter {             // What was painted in the drive's own colours where the button then went.
            Rect button;const skateboard::Theme& t;bool there=false,drive=false,covered=false;Under(Rect b,const skateboard::Theme& theme):button(b),t(theme) {}
            void fill(Rect r,uint16_t c) override {
                if(r.x==button.x && r.y==button.y && r.w==button.w && r.h==button.h){there=true;return;}
                if(there || r.w>=button.w || (c!=t.accent && c!=t.success && c!=t.danger && c!=t.bright && c!=t.muted))return;
                drive=true;covered|=!apart(r,button);
            }
            void pixels(int,int,const uint16_t*,int) override {}
        };
        const auto clear=[&] {                                // The button is there, and nothing of the drive under it.
            const auto whole=app.files().contentSize();Under under(track.button(whole),app.theme());track.paint(under,whole,app.theme());
            assert(track.offered() && under.there && under.drive && !under.covered);
        };
        // Not cut (Said looks), and what is at the foot over nothing else there.
        const auto readable=[&](const char* button) {
            const auto s=said();const auto* word=s.find(button);const Rect b=find(T::Closer);assert(word && b.w && within(word->box,b));
            const Said::Word* scale=nullptr;for(const auto& w:s.words)if(w.text.size()>3 && (w.text.substr(w.text.size()-3)==" mi" || w.text.substr(w.text.size()-3)==" ft"))scale=&w;assert(scale);
            const auto* hint=s.find("TAP MAP TO MOVE");assert((hint!=nullptr)==!std::strcmp(button,"WHOLE"));
            if(hint){const Rect list=find(F::Primary);assert(apart(hint->box,room()) && (!list.w || apart(hint->box,list)) && hint->box.y>=room().y+room().h);}
        };

        // Longer than the cameras are marked for whole: CLOSER is there as FOLLOW is on DRIVE, the drive all to be seen beside it.
        drove({{0.5,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.66}});match(0.51,0.53);match(0.5101,0.5301);match(0.495,0.595);match(0.50,0.64);open();
        assert(track.mapped() && drawing->zoom()<14 && !track.closer() && track.groupCount()>=2);
        const Rect button=find(T::Closer);
        assert(button.w==follow.w && button.h==follow.h && button.x==follow.x);
        clear();readable("CLOSER");assert(said().find("4 ALERT MATCHES"));
        const auto whole=glass();const auto wholeZoom=drawing->zoom();
        // To the zoom of every mark, round the first match, and what the button does then is on it.
        tap(T::Closer);turn();assert(track.closer() && drawing->zoom()==14 && inMiddle(0.51,0.53));readable("WHOLE");
        {const Rect b=find(T::Closer);assert(b.x==button.x && b.y==button.y && b.w==button.w && b.h==button.h);}
        assert(find(F::Navigate).w && find(F::Primary).w && find(K::BarHome).w);
        const auto closer=glass();assert(closer!=whole);
        // WHOLE: what was shown before, to the pixel; and CLOSER again is the first match again.
        tap(T::Closer);turn();assert(!track.closer() && drawing->zoom()==wholeZoom && glass()==whole);
        tap(T::Closer);turn();assert(glass()==closer);
        // A tap brings what was under it to the middle, at the same zoom; a finger that slid along the map does nothing, nor does one on the map's foot.
        const auto spot=[&](int across,int down) {const auto g=drawing->ground();return skateboard::Point{g.x+g.w*across/10,g.y+g.h*down/10};};
        const auto empty=[&](skateboard::Point at) {assert(app.hits(size).at(at)==T::Move);return at;};
        for(const auto& p:{spot(8,8),spot(6,9),spot(8,1)}) {
            const auto at=drawing->placeAt(p.x,p.y);touch(empty(p));turn();
            int x=0,y=0;drawing->at(at,x,y);assert(std::abs(x-middle().x)<=1 && std::abs(y-middle().y)<=1 && drawing->zoom()==14 && track.closer());readable("WHOLE");
        }
        {const auto was=place();const auto p=empty(spot(8,8)),q=empty(spot(6,8));finger(p,q);turn();assert(same(place(),was));
         touch({room().w/2,room().y+room().h-2});turn();assert(same(place(),was));
         finger(p,{p.x+3,p.y-3});turn();assert(!same(place(),was));}
        // A match that is on the glass opens its own page, and coming back from it, or from LIST, or from one of the header's own pages, it is as it was left.
        tap(T::Closer);tap(T::Closer);turn();touch(empty(spot(5,8)));turn();
        {const auto left=glass();const auto was=place();assert(left!=closer && track.groupCount()==1 && track.group(0).count==2);
         const Rect mark=track.groupRect(0);touch({mark.x+mark.w/2,mark.y+mark.h/2});turn();assert(app.files().page()==F::Mark);app.perform(F::Navigate);turn();
         assert(app.files().page()==F::Track && track.closer() && same(place(),was) && glass()==left);
         tap(F::Primary);turn(3);assert(app.files().page()==F::Marks);app.perform(F::Navigate);assert(glass()==left);turn();assert(glass()==left);
         for(const skateboard::Action page:{skateboard::Action{K::OpenGps},skateboard::Action{K::OpenStatus}}){elsewhere(page);assert(track.closer() && same(place(),was) && glass()==left);}
         // The map lent elsewhere and back: the plain ground meanwhile, with no button that would do nothing, and then the same place.
         app.trackMap(drawing.get(),nullptr);assert(!track.mapped() && track.drawn() && !find(T::Closer).w && !find(T::Move).w && said().find("NORTH UP") && said().find("4 ALERT MATCHES"));
         app.trackMap(drawing.get(),&ground);turn();assert(glass()==left);}
        // Another drive opened, and the same one again, is whole.
        open();assert(!track.closer() && glass()==whole);
        // Along the drive from its start to its end by taps alone: on where the way leaves the map each time, and no step loses it.
        drove({{0.5,0.5},{0.51,0.56},{0.49,0.60},{0.50,0.66}});open();assert(said().find("NO ALERT MATCHES"));clear();
        tap(T::Closer);turn();assert(track.closer() && inMiddle(0.5,0.5) && drawing->startShown());readable("WHOLE");
        int steps=0;double reached=0.5;
        for(;steps<60 && reached<0.66;++steps) {
            const auto g=drawing->ground();double next=reached;skateboard::Point to{};
            for(int i=0;i<=1600;++i) {                         // The furthest along that a finger can be put on.
                const double east=0.5+0.16*i/1600,north=east<0.56?0.5+(east-0.5)/6:east<0.60?0.51-(east-0.56)/2:0.49+(east-0.60)/6;int x=0,y=0;drawing->at(squares::share(north,east),x,y);
                if(skateboard::contains({g.x+4,g.y+4,g.w-8,g.h-8},x,y) && app.hits(size).at({x,y})==T::Move && east>next){next=east;to={x,y};}
            }
            if(next<=reached+1e-6)break;
            touch(to);turn();reached=next;assert(track.closer() && drawing->mapped() && drawing->dotCount());
        }
        assert(reached>=0.6599 && steps<=40 && !drawing->startShown() && drawing->endShown());
        // Too long for the map while it is whole: on the plain ground beside the button, and closer it has the map; back out, the same plain ground.
        drove({{0.5,0.5},{0.9,2.0},{0.4,2.6},{0.7,3.1}});match(0.8,1.6);open();
        const bool far=!track.mapped();if(far){assert(said().find("NORTH UP") && track.dotCount());}
        ground.has=0x1F000;open();assert(!track.mapped() && track.drawn() && said().find("NORTH UP"));clear();readable("CLOSER");
        {const auto plain=glass();tap(T::Closer);turn();assert(track.closer() && drawing->zoom()==14 && inMiddle(0.8,1.6) && !said().find("NORTH UP"));readable("WHOLE");
         tap(T::Closer);turn();assert(!track.mapped() && glass()==plain);}
        // No map on the card: the plain ground, all the page's, with nothing to press or to tap on it, and no word of either.
        ground.has=0;open();assert(!track.mapped() && !find(T::Closer).w && !find(T::Move).w && !said().find("CLOSER") && !said().find("TAP MAP TO MOVE"));
        // Nor with maps of elsewhere only. One that holds a later match and not the first is gone to there.
        ground.has=0x1FC00;ground.of={10,10,11,11};open();assert(!track.mapped() && !find(T::Closer).w);
        drove({{0.5,0.5},{0.6,0.9}});match(0.52,0.58);match(0.56,0.74);ground.of={0.55,0.72,0.7,1.0};open();assert(find(T::Closer).w);tap(T::Closer);turn();assert(track.closer() && inMiddle(0.56,0.74));
        // So is one that holds a match and nothing of the drive's own ends and middle, whose whole is on the plain ground.
        ground.of={0.51,0.57,0.53,0.59};open();assert(!track.mapped());clear();tap(T::Closer);turn();assert(track.closer() && inMiddle(0.52,0.58));
        ground.of={0.55,0.72,0.7,1.0};open();tap(T::Closer);turn();
        // Past that map's edge the way goes on over the bare ground, which is said, and a tap comes back.
        assert(said().find("(C) SOMEBODY'S MAP OF NOWHERE AT ALL"));
        for(int i=0;i<6 && !said().find("NO MAP HERE");++i) {  // Whose map it is, as long as any of it is on the page.
            const auto s=said();assert(s.find("(C) SOMEBODY'S MAP OF NOWHERE AT ALL"));touch(empty(spot(2,8)));turn();
        }
        assert(track.closer() && drawing->zoom()==14 && !ground.zoomsAt(place()) && said().find("NO MAP HERE") && !said().find("(C) SOMEBODY'S MAP OF NOWHERE AT ALL"));readable("WHOLE");
        {const auto g=drawing->ground();for(int right=0;right<g.w;right+=2)for(const int down:{0,g.h-1})assert(!ground.zoomsAt(drawing->placeAt(g.x+right,g.y+down)));}
        for(int i=0;i<6 && !ground.zoomsAt(place());++i){touch(empty(spot(8,3)));turn();}
        assert(ground.zoomsAt(place()) && said().find("(C) SOMEBODY'S MAP OF NOWHERE AT ALL"));
        ground.some=false;touch(empty(spot(8,8)));turn();assert(track.closer() && said().find("NO MAP HERE"));readable("WHOLE");ground.some=true;ground.of={-90,-180,90,180};
        // Already as close when whole, a drive of one place, and one with no place in it: no button, and a tap on the map is nothing.
        drove({{0.5,0.5},{0.502,0.504}});match(0.501,0.502);open();assert(track.mapped() && drawing->zoom()>=14 && !find(T::Closer).w && !find(T::Move).w && !said().find("CLOSER"));
        {const auto was=glass();touch(spot(9,9));turn();assert(glass()==was);}
        drove({{0.5,0.5}});open();assert(track.mapped() && !find(T::Closer).w);
        route->clear();open();assert(!track.drawn() && !find(T::Closer).w && said().find("NO TRACK IN IT"));
        // A map with other zooms: the nearest that marks every kind, and with none that does, the deepest, where that is closer.
        struct Zooms {uint32_t has;int closer;};
        drove({{0.5,0.5},{0.56,0.7},{0.45,size.width==800?1.3:0.9}});match(0.52,0.58);
        for(const Zooms z:{Zooms{1u<<9|1u<<13|1u<<16,13},Zooms{1u<<9|1u<<16|1u<<18,16},Zooms{1u<<9|1u<<12|1u<<15,15},Zooms{1u<<9|1u<<11|1u<<12,12},Zooms{1u<<9,-1}}) {
            ground.has=z.has;open();assert(track.mapped() && drawing->zoom()==9);if(z.closer<0){assert(!find(T::Closer).w);continue;}
            clear();tap(T::Closer);turn();assert(track.closer() && drawing->zoom()==z.closer && inMiddle(0.52,0.58));touch(empty(spot(8,8)));turn();assert(drawing->zoom()==z.closer);readable("WHOLE");
        }
        ground.has=0x1FFFF;
        // The match first and far from the way; the date line, with the map's own edge a tap away; and far north.
        drove({{0.5,0.5},{0.51,0.52}});match(1.5,2.5);open();clear();tap(T::Closer);turn();assert(track.closer() && inMiddle(1.5,2.5) && !drawing->startShown() && !drawing->endShown());readable("WHOLE");touch(empty(spot(8,8)));turn();assert(track.closer());
        // The scale is that of the place shown, not of the drive's end: at 60 north a mile is twice as long on the map.
        drove({{60.01,0.5},{0.5,0.6}});match(60,0.5);open();tap(T::Closer);turn();assert(inMiddle(60,0.5) && said().find(size.width==800?"0.5 mi":"1000 ft"));
        drove({{0.5,179.6},{0.52,179.999}});match(0.519,179.998);open();clear();tap(T::Closer);turn();assert(inMiddle(0.519,179.998));
        for(int i=0;i<4;++i){touch(empty(spot(9,8)));turn();}
        assert(track.closer() && place().x>=0xFFFFF000u);readable("WHOLE");touch(empty(spot(1,8)));turn();assert(place().x<0xFFFFF000u && track.closer());
        drove({{84.9,0.5},{85.04,1.4}});match(85.04,1.39);open();clear();tap(T::Closer);turn();assert(track.closer() && drawing->zoom()==14);for(int i=0;i<4;++i){touch(empty(spot(9,8)));turn();}readable("WHOLE");
        // As many matches as a drive keeps, all on the glass and each by itself: every one is there to be touched, and so is all that the frame and the bar have.
        drove({{0.5,0.5},{0.53,0.9}});for(int i=0;i<32;++i){const int k=(i+20)%32;match(0.52+(k/8-2)*36*360/4194304.0,0.7+(k%8-4)*36*360/4194304.0);}
        open();tap(T::Closer);turn();assert(track.groupCount()==32);
        for(const skateboard::Action a:{skateboard::Action{F::Navigate},skateboard::Action{F::Primary},skateboard::Action{T::Closer},skateboard::Action{T::Move},skateboard::Action{K::BarHome},skateboard::Action{K::BarDrive},skateboard::Action{K::BarAlerts},skateboard::Action{K::BarNearby}})assert(find(a).w);
        {auto list=app.hits(size);assert(list.add({0,0,1,1},1));}   // A notice's bar has room yet.
        for(std::size_t i=0;i<32;++i){const auto& g=track.group(i);const auto at=app.hits(size).at({g.x,g.y});assert(at==T::MarkBase+g.first || skateboard::contains(find(T::Closer),g.x,g.y));}
        // The card taken out and put back, as each board says it: the handheld takes the map away and gives it back, and the 4.3" board says there
        // is no card and reads the drive again. On both the place is kept, and on both another card's drive of that number is shown whole.
        for(const bool hand:{true,false}) {
            drove({{0.5,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.66}});match(0.51,0.53);open();const auto whole=glass();tap(T::Closer);turn();touch(empty(spot(8,8)));turn();const auto was=place();const auto left=glass();
            if(hand){app.trackMap(drawing.get(),nullptr);turn();assert(!track.mapped() && !find(T::Closer).w);app.trackMap(drawing.get(),&ground);turn();}
            else {F::DriveFacts none;none.state=F::DriveFacts::NoCard;app.filesDrive(none);turn();assert(said().find("NO CARD") && !find(T::Closer).w);readAgain();}
            assert(track.closer() && same(place(),was) && glass()==left);
            elsewhere(K::OpenGps);assert(track.closer() && same(place(),was) && glass()==left);
            // The same start and another end, and the other way about.
            for(const bool start:{true,false}) {
                if(!track.closer()){tap(T::Closer);turn();}
                if(start)drove({{0.5,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.67}});else drove({{0.501,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.67}});
                match(0.51,0.53);elsewhere(K::OpenGps);assert(track.mapped() && !track.closer());readable("CLOSER");
            }
            drove({{0.5,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.66}});match(0.51,0.53);elsewhere(K::OpenGps);assert(glass()==whole);
        }
        // A tap put down before the last one's picture is on the glass was put on the picture before it: the map does not move by it, nor does a match open.
        // The kit's own loop, on a display that takes all it is given. The button is where it was, and is taken.
        {
            struct Taken final : skateboard::Display {bool write(Rect,const uint16_t*) override {return true;}} display;
            drove({{0.5,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.66}});match(0.51,0.53);match(0.50,0.64);open();turn(20);tap(T::Closer);turn();
            std::vector<uint16_t> strip(static_cast<std::size_t>(size.width)*8);skateboard::Runtime loop(app,size,strip.data(),strip.size());assert(loop.start());
            const auto settle=[&] {for(int i=0;i<400;++i)loop.step(now,display);assert(!loop.busy());};
            const auto press=[&](skateboard::Point p) {loop.pointer({skateboard::PointerPhase::Down,p,app.generation()});loop.pointer({skateboard::PointerPhase::Up,p,app.generation()});};
            const auto begun=[&] {for(int i=0;i<3;++i)loop.step(now,display);assert(loop.busy());};
            settle();const auto p=empty(spot(8,9));auto at=drawing->placeAt(p.x,p.y);
            const auto there=[&] {int x=0,y=0;drawing->at(at,x,y);return std::abs(x-middle().x)<=1 && std::abs(y-middle().y)<=1;};
            press(p);begun();assert(there());press(p);settle();assert(track.closer() && there());
            // Put down before and let go after is the same; the next, on the new picture, moves it.
            at=drawing->placeAt(p.x,p.y);press(p);begun();loop.pointer({skateboard::PointerPhase::Down,p,app.generation()});settle();loop.pointer({skateboard::PointerPhase::Up,p,app.generation()});settle();assert(there());
            at=drawing->placeAt(p.x,p.y);press(p);settle();assert(there());
            // WHOLE while the map moves is WHOLE, and a match that then comes under the finger is not opened; nor is the map moved by a tap on the whole drive.
            const Rect b=find(T::Closer);const skateboard::Point button{b.x+b.w/2,b.y+b.h/2};
            press(p);begun();press(button);settle();assert(!track.closer() && track.mapped());
            {const auto& g=track.group(1);const skateboard::Point far{g.x,g.y};assert(app.hits(size).at(far)==T::MarkBase+g.first);
             press(button);begun();press(far);settle();assert(app.files().page()==F::Track && track.closer() && inMiddle(0.51,0.53));
             press(button);begun();press(far);settle();assert(app.files().page()==F::Track && !track.closer());
             press(far);settle();assert(app.files().page()==F::Mark);}
            // Read again, the drive is whole on the plain ground until the map is back. A match touched there, as the closer view is being drawn, moves nothing.
            app.perform(F::Navigate);turn();if(!track.closer()){tap(T::Closer);turn();}
            const auto kept=place();F::DriveFacts part;part.state=F::DriveFacts::Reading;part.percent=40;part.route=route.get();app.filesDrive(part);settle();
            assert(!track.mapped() && track.groupCount());const skateboard::Point old{track.group(0).x,track.group(0).y};assert(app.hits(size).at(old)>=T::MarkBase);
            app.filesDrive(facts);for(int i=0;i<4000 && !app.trackMapShown();++i)loop.step(now+=20,display);
            assert(app.trackMapShown());begun();press(old);settle();assert(app.files().page()==F::Track && track.closer() && same(place(),kept));
            press(empty(spot(8,9)));settle();assert(track.closer() && !same(place(),kept));
        }
        // The end's flag is where the drive ends and nowhere else: not where the way leaves the page.
        {
            const auto bright=[&] {                            // Nothing else on the ground is that colour but the button's own word.
                const auto all=glass();const auto g=drawing->ground();const Rect b=find(T::Closer);int n=0;
                for(int y=g.y;y<g.y+g.h;++y)for(int x=g.x;x<g.x+g.w;++x)n+=!skateboard::contains(b,x,y) && all[static_cast<std::size_t>(y)*size.width+x]==app.theme().bright;
                return n;
            };
            drove({{0.5,0.5},{0.5,0.66}});open();assert(bright());tap(T::Closer);turn();
            assert(track.closer() && !drawing->endShown() && drawing->dotCount() && drawing->dot(drawing->dotCount()-1).x>=drawing->ground().w-1 && !bright());
            for(int i=0;i<60 && !drawing->endShown();++i){touch(empty(spot(9,5)));turn();}
            assert(drawing->endShown() && bright());
        }
        // A match on the ground's last rows is cut at the page's foot, whose words stay as they are.
        {
            drove({{0.5,0.5},{0.52,0.56},{0.49,0.60},{0.50,0.66}});match(0.51,0.53);open();tap(T::Closer);turn();
            const auto foot=[&] {const auto all=glass();const auto g=drawing->ground();return std::vector<uint16_t>(all.begin()+(g.y+g.h)*size.width,all.begin()+(room().y+room().h)*size.width);};
            const auto was=foot();const auto g=drawing->ground();const auto low=drawing->placeAt(g.x+g.w/4,g.y+g.h-1);
            match(squares::north(low.y),low.x/4294967296.0*360-180);app.filesDrive(facts);turn();
            assert(track.closer() && track.groupCount()==2 && track.groupRect(1).y<g.y+g.h && track.groupRect(1).y+track.groupRect(1).h>g.y+g.h+2 && foot()==was);
        }
        // On a map the button takes no zoom and no map from a drive. Without it, for what it would be:
        auto alone=std::make_unique<manager::MapTrail>();
        const auto asWithout=[&] {
            std::vector<Share> beside;for(std::size_t i=0;i<route->markCount;++i)beside.push_back(squares::share(route->marks[i].north*1e-6,route->marks[i].east*1e-6));
            alone->end(manager::MapTrail::End::Flag);alone->saved(beside.data(),beside.size());const bool there=alone->place(room(),skateboard::sized(skateboard::slick,size).textScale,*route,&ground);
            return there==track.mapped() && (!there || alone->zoom()==drawing->zoom());
        };
        const auto pixels=[&](int zoom,double wide,double high,bool down) {   // A drive so many pixels across and down, round its own top left corner.
            const double across=360.0/(256.0*(1<<zoom)),east=wide*across,south=high*across;
            if(down)drove({{0.5+south,0.5},{0.5,0.5},{0.5,0.5+east}});else drove({{0.5+south,0.5},{0.5+south,0.5+east},{0.5,0.5+east}});
        };
        {
            ground.has=1u<<11|1u<<14;const int scale=skateboard::sized(skateboard::slick,size).textScale;const Rect b=track.button(app.files().contentSize());open();
            const auto g=drawing->ground();const double wide=g.w-14*scale,high=g.h-20*scale-2;
            // Moved over it is clear, with the way down the right of the button: so it is moved, at its own zoom.
            pixels(11,wide-b.x-b.w-4,high-4,true);open();assert(track.mapped() && drawing->zoom()==11 && asWithout());clear();
            {int x=0,y=0,moved=0;alone->at(route->points[0].north,route->points[0].east,x,y);drawing->at(route->points[0].north,route->points[0].east,moved,y);assert(x<b.x+b.w+7*scale && moved>x);}
            // It all but fills the page, and no moving would clear it: it is where it was, at its zoom.
            for(const bool down:{true,false}) {
                pixels(11,wide-(down?4:30),high-4,down);open();assert(track.mapped() && drawing->zoom()==11 && asWithout() && track.offered());
                int x=0,y=0,was=0,wasY=0;alone->at(route->last.north,route->last.east,was,wasY);drawing->at(route->last.north,route->last.east,x,y);assert(x==was && y==wasY);
            }
        }
        {   // As wide as the page, so nothing is won by moving it right: moved down it is clear of the button, at its own zoom.
            const int scale=skateboard::sized(skateboard::slick,size).textScale;const Rect b=track.button(app.files().contentSize());const auto g=drawing->ground();int cleared=0;
            for(int high=10;high<g.h-20*scale-2;high+=3) {
                pixels(11,g.w-14*scale-4,high,false);open();if(!track.mapped() || drawing->zoom()!=11)continue;
                assert(asWithout());int x=0,y=0,was=0;alone->at(route->points[0].north,route->points[0].east,x,was);drawing->at(route->points[0].north,route->points[0].east,x,y);
                assert(y>=was);cleared+=y>was && was<b.y+b.h+7*scale && y>=b.y+b.h+7*scale;
            }
            assert(cleared>3);
        }
        // Drives of many shapes, whole, on a map and on the plain ground: each at the zoom it had, and on the plain ground nothing of any is under the button.
        uint32_t seed=7+text;const auto any=[&] {seed=seed*1664525u+1013904223u;return (seed>>8)/16777216.0;};
        int offered=0,plain=0;
        for(int i=0;i<80;++i) {
            ground.has=i%2?0x1FFFF:1u<<14;route->clear();matches=0;double north=0.5,east=0.5;const double step=0.002+any()*0.02;const int long_=20+static_cast<int>(any()*200);double heading=any()*6.283;
            for(int k=0;k<long_;++k){heading+=(any()-0.5)*0.9;north+=std::sin(heading)*step;east+=std::cos(heading)*step;route->point(north,east,k%50==49);if(k%37==5)match(north+(any()-0.5)*step,east+(any()-0.5)*step);}
            open();assert(asWithout());if(track.offered()){(track.mapped()?offered:plain)++;if(!track.mapped())clear();}
        }
        assert(offered>30 && plain>30);
    }
    {   // The 4.3" board's squares, kept in a few places that both pages write over: each page's own picture is there when it is back.
        using K=lookout::LookoutApp;using F=lookout::FilesApp;using Way=lookout::manager::Way;namespace squares=lookout::manager::squares;
        constexpr skateboard::Size size{800,480};constexpr std::size_t places=20;
        struct Told {                                          // A square is one colour, by its number, so no two near each other are alike.
            bool read(uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {std::fill_n(into,squares::pixels,static_cast<uint16_t>(column*2654435761u>>16^row*40503u^zoom*977u));return true;}
        } reader;
        std::vector<uint16_t> memory(places*squares::pixels);
        auto made=std::make_unique<lookout::manager::SquareCache<Told>>(reader,memory.data(),places,1u<<12|1u<<14|1u<<16,"A MAP OF NOWHERE");auto& cache=*made;
        skateboard::Input input;auto board=std::make_unique<K>(input,size,lookout::LookoutFeeds{});K& app=*board;
        uint32_t now=1000;
        const auto turn=[&] {app.tick(now+=1000);while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);};
        const auto glass=[&] {   // The page's own part: the header's clock and the like go on.
            std::vector<uint16_t> all(static_cast<std::size_t>(size.width)*size.height);skateboard::RasterPainter p(all.data(),size.width,0,size.height);app.paint(p,size,app.theme());
            return std::vector<uint16_t>(all.begin()+size.width*100,all.begin()+size.width*300);
        };
        auto live=std::make_unique<lookout::drives::Route>(),saved=std::make_unique<lookout::drives::Route>();live->clear();saved->clear();
        for(int i=0;i<40;++i)live->point(0.5+i*0.0001,0.5+i*0.0002,false);
        for(int i=0;i<60;++i)saved->point(0.7+i*0.0001,0.7+i*0.0003,false);
        auto kept=std::make_unique<Way>();Way& way=*kept;way.from(live.get(),&cache);way.follow(true);
        auto drawing=std::make_unique<lookout::manager::MapTrail>();app.driveWay(&way);app.trackMap(drawing.get(),&cache);
        app.perform(K::BarDrive);for(int i=0;i<10;++i)turn();   // Until whose map it is has been said.
        const auto drive=glass();const auto readsFirst=cache.reads();
        app.files().enableFolders();app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+2);app.files().openRecordings();
        const F::Entry folder{"Drive 003",0,false,0,true};app.filesList(&folder,1,1,0,true);app.perform(F::RowBase);
        F::DriveFacts facts;facts.state=F::DriveFacts::Ready;facts.whole=true;facts.route=saved.get();app.filesDrive(facts);app.perform(F::ButtonB);turn();
        assert(app.trackMapShown() && app.files().trackPage().mapped() && cache.reads()>readsFirst);const auto track=glass();assert(track!=drive);
        // Another part of the map, by way of the live page's own zoom: with so few places kept, the first page's are written over.
        for(int i=0;i<30;++i){live->point(0.5+i*0.01,0.6,false);way.changed();turn();}
        assert(glass()==track);
        live->clear();for(int i=0;i<40;++i)live->point(0.5+i*0.0001,0.5+i*0.0002,false);way.changed();
        app.perform(K::BarDrive);turn();assert(!app.trackMapShown() && way.mapped() && glass()==drive);
        app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+2);
        if(app.files().page()!=F::Track){app.files().openRecordings();app.filesList(&folder,1,1,0,true);app.perform(F::RowBase);app.filesDrive(facts);app.perform(F::ButtonB);}
        turn();assert(glass()==track);
    }
    // The 4.3" handheld on its side: its page as it was before the map could be moved by hand, to the pixel, but for the left
    // side: the counts are where FOLLOW was, and closer, wider and the way back are under them, each where it is touched.
    for(uint8_t text=0;text<3;++text)for(const bool going:{false,true}) {
        using K=lookout::LookoutApp;using D=lookout::DriveApp;using Way=lookout::manager::Way;
        const skateboard::Size size{800,480};
        Plain squares;auto route=std::make_unique<lookout::drives::Route>();route->clear();
        for(int i=0;i<40;++i)route->point(0.5+i*0.0001,0.5+i*0.0002,false);
        std::vector<uint16_t> seen[2];
        for(const bool byHand:{false,true}) {
            skateboard::Input input;auto made=std::make_unique<K>(input,size,lookout::LookoutFeeds{});K& app=*made;
            lookout::SettingsApp::Values v;v.textSize=text;app.loadSettings(v);
            auto kept=std::make_unique<Way>();Way& way=*kept;way.from(route.get(),&squares);way.follow(true);
            if(byHand){app.driveMap(&way);app.driveMapThere(true);}else app.driveWay(&way);
            uint32_t now=1000;app.tick(now);
            Report r;r.stage=Report::Ready;r.card=1;r.fixed=r.dated=true;r.pace=lookout::wifidwell::Balance;app.driveReport(r);
            app.perform(K::BarDrive);app.tick(now+=1000);while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);
            if(going){app.perform(D::Primary);r.stage=Report::Collecting;r.elapsed=844000;r.metres=8433;r.wifiRows=963;r.bleRows=272;app.driveReport(r);app.tick(now+=1000);}
            way.end(lookout::manager::MapTrail::End::Dot);way.follow(true);app.tick(now+=1000);
            const auto frame=[&] {std::vector<uint16_t> all(static_cast<std::size_t>(size.width)*size.height);skateboard::RasterPainter p(all.data(),size.width,0,size.height);app.paint(p,size,app.theme());return all;};
            seen[byHand]=frame();
            if(!byHand)continue;
            const int scale=app.theme().textScale;const Rect room=app.drive().wayRoom();const auto o=lookout::overSmall(room,scale);
            assert(o.wide && room.w==800 && o.back.x-o.in.x-o.in.w>=12 && o.in.x>o.out.x+o.out.w && o.back.w>=5*12+8);
            const Rect column{room.x+6,o.counts.y,lookout::overColumn(3),o.in.y+o.in.h-o.counts.y};const int up=lookout::overHigh(scale)+4;
            assert(o.in.y>=o.counts.y+o.counts.h+8 && o.in.y+o.in.h<=room.y+room.h-8 && o.counts.y==lookout::overButton(room,scale).y);
            for(int y=0;y<o.counts.h;++y)for(int x=o.counts.x;x<o.counts.x+o.counts.w;++x) {      // The counts are the same, higher; between two of them is map.
                bool between=false;for(int i=0;i<3;++i){const Rect t=skateboard::cell(o.counts,i,1,4,4);between=between || (o.counts.y+y>=t.y+t.h && o.counts.y+y<t.y+t.h+4);}
                if(!between)assert(seen[0][static_cast<std::size_t>((o.counts.y+y+up)*size.width+x)]==seen[1][static_cast<std::size_t>((o.counts.y+y)*size.width+x)]);
            }
            for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)
                if(!skateboard::contains(column,x,y))assert(seen[0][static_cast<std::size_t>(y*size.width+x)]==seen[1][static_cast<std::size_t>(y*size.width+x)]);
            const auto at=[&](const Rect& b){return app.hits(size).at({b.x+b.w/2,b.y+b.h/2});};
            {   // The recording's own button is touched where its word is written, at every size of text.
                Said s;app.paint(s,size,app.theme());const auto* w=s.find(going?"STOP DRIVE":"START DRIVE");assert(w);
                for(const skateboard::Point p:{skateboard::Point{w->box.x+2,w->box.y+w->box.h/2},skateboard::Point{w->box.x+w->box.w-3,w->box.y+w->box.h/2}})assert(app.hits(size).at(p)==D::Primary);}
            const auto h=way.hand();assert(h.back && at(o.back)==lookout::OverBack && at(o.in)==(h.in?lookout::OverIn:0) && at(o.out)==(h.out?lookout::OverOut:0) && h.out);
            const auto tap=[&](const Rect& b){const skateboard::Point p{b.x+b.w/2,b.y+b.h/2};const auto g=input.generation();for(const auto phase:{skateboard::PointerPhase::Down,skateboard::PointerPhase::Up})if(const auto did=app.dispatch({phase,p,g},true))app.perform(did);app.tick(now+=1000);frame();};
            tap(o.out);assert(frame()!=seen[1] && !std::strcmp(way.hand().back,"ME"));
            tap(o.back);assert(frame()==seen[1]);
            tap(o.back);assert(!way.following() && !std::strcmp(way.hand().back,"ME"));tap(o.back);assert(way.following());
            // A finger on the map drags it, and ME brings it back.
            {const auto g=input.generation();for(const auto& [phase,p]:{std::pair{skateboard::PointerPhase::Down,skateboard::Point{400,200}},std::pair{skateboard::PointerPhase::Move,skateboard::Point{460,240}},std::pair{skateboard::PointerPhase::Up,skateboard::Point{460,240}}}){
                if(const auto did=app.dispatch({phase,p,g},true))app.perform(did);app.tick(now+=50);frame();}}
            assert(frame()!=seen[1] && way.hand().away);tap(o.back);assert(frame()==seen[1]);
        }
    }
    // The handheld's two pages, both ways up and at every text size SETTINGS has: automatic, small and large.
    using K=lookout::LookoutApp;using D=lookout::DriveApp;using Way=lookout::manager::Way;
    for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{480,800}})for(uint8_t text=0;text<3;++text) {
        skateboard::Input input;auto made=std::make_unique<K>(input,size,lookout::LookoutFeeds{});K& app=*made;assert(app.valid());
        lookout::SettingsApp::Values v;v.portrait=size.height>size.width;v.textSize=text;app.loadSettings(v);
        uint32_t now=1000;app.tick(now);
        const auto quiet=[&] {while(app.bannerShown())app.perform(app.alertShowing()?K::DismissAlert:K::DismissNodeJoins);};
        const auto frame=[&] {std::vector<uint16_t> all(static_cast<std::size_t>(size.width)*size.height);skateboard::RasterPainter p(all.data(),size.width,0,size.height);app.paint(p,size,app.theme());return all;};
        const auto find=[&](skateboard::Action wanted) {
            Rect box{};const auto hits=app.hits(size);
            for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(hits.at({x,y})==wanted) {
                if(!box.w)box={x,y,1,1};
                box.w=std::max(box.w,x-box.x+1);box.h=y-box.y+1;
            }
            return box;
        };
        const auto tap=[&](Rect r) {
            assert(r.w);const skateboard::Point at{r.x+r.w/2,r.y+r.h/2};const auto g=input.generation();
            for(const auto phase:{skateboard::PointerPhase::Down,skateboard::PointerPhase::Up})if(const auto did=app.dispatch({phase,at,g},true))app.perform(did);
        };
        const auto said=[&] {Said s;app.paint(s,size,app.theme());return s;};
        Report r;r.stage=Report::Ready;r.card=1;r.fixed=r.dated=true;r.pace=lookout::wifidwell::Balance;app.driveReport(r);
        app.perform(K::BarDrive);app.tick(now+=1000);quiet();
        const auto without=frame();
        // A way to draw and no map: nothing is offered, and the page is as it was to the pixel.
        Plain squares;auto route=std::make_unique<lookout::drives::Route>();route->clear();
        for(int i=0;i<40;++i)route->point(0.5+i*0.0001,0.5+i*0.0002,false);
        auto kept=std::make_unique<Way>();Way& way=*kept;way.from(route.get(),&squares);way.follow(true);
        app.driveMap(&way);app.tick(now+=1000);
        assert(!app.drive().mapShown() && !find(Way::Follow).w && find(D::Primary).w && find(D::OpenLowBand).w);
        assert(frame()==without);
        // A map on the card and no memory for it: said where MAP would be, clear of the other button, and gone when there is some or no card.
        app.driveMapNoRoom(true);assert(app.tick(now+=1000) && frame()!=without && find(D::OpenLowBand).w);
        {const auto s=said();const auto* first=s.find("NO MEMORY");const auto* last=s.find("FOR A MAP");const Rect other=find(D::ButtonA);
         assert(first && last && other.w && apart(first->box,other) && apart(last->box,other) && apart(first->box,last->box) && s.find("NETWORKS BY CH"));}
        app.driveMapNoRoom(true);app.driveMapNoRoom(false);assert(app.tick(now+=1000) && frame()==without);
        app.driveMapNoRoom(true);
        // A map: DRIVE is on it, and no button on it leads to the channels. They are NEARBY's.
        app.driveMapThere(true);app.tick(now+=1000);
        assert(app.drive().mapShown() && way.mapped() && find(Way::Follow).w && !find(D::OpenLowBand).w && !said().find("NO MEMORY"));
        app.driveMapNoRoom(false);
        {const auto s=said();assert(!s.find("CHANNELS") && !s.find("MAP"));}
        // The card taken out and put back: the channels while it is out, to the pixel as they were, and the map again.
        app.driveMapThere(false);assert(find(D::OpenLowBand).w && !app.drive().mapShown());assert(app.tick(now+=1000) && frame()==without);
        app.perform(K::BarHome);app.perform(K::BarDrive);app.driveMapThere(true);app.tick(now+=1000);assert(app.drive().mapShown());
        // Everything over the map, for every word the recording can say: on the screen, clear of each other, of a
        // notice, of the way's own button and foot, and of the middle, where the person is; and nothing cut.
        const auto check=[&](bool touchStatus) {
            const auto s=said();
            const auto child=skateboard::navBarContent(size);const Rect room=app.drive().wayRoom();
            const int scale=app.theme().textScale;
            const int head=room.y;const auto o=lookout::overSmall({0,head,child.width,child.height-head},scale);
            assert(same(o.map,room) && within(o.panel,{0,head,child.width,child.height-head}) && apart(o.panel,room) && o.panel.w*o.panel.h+room.w*room.h==child.width*(child.height-head));
            const Rect middle{room.x+room.w/2-32,room.y+room.h/2-32,64,64},notice=skateboard::bannerBounds(size);
            const int footWide=242,foot=lookout::overFoot(scale);
            const Rect wayFoot{room.x+(room.w-footWide)/2,room.y+room.h-foot,footWide,foot};
            std::vector<Rect> all{middle,notice,wayFoot,o.in,o.out};
            const auto hand=way.hand();assert(!!find(lookout::OverBack).w==!!hand.back);
            for(const Rect& r:{o.in,o.out,o.back}){const Rect t=lookout::overTouch(o,r);assert(r.w>=36 && r.h>=32 && within(r,t) && t.w>=44 && t.h>=38 && within(t,room) && apart(t,o.counts) && apart(t,middle));}
            assert(same(o.button,{o.button.x,o.button.y,o.second.w,o.second.h}) && o.button.h==o.second.h && o.button.w>=64);
            assert(o.back.y-o.out.y-o.out.h>=2*(o.out.y-o.in.y-o.in.h) && o.back.w>=5*6+14);      // Told from the two that zoom, and its longest word clear of its edge.
            if(hand.back){assert(same(find(lookout::OverBack),lookout::overTouch(o,o.back)) && s.find(hand.back));all.push_back(o.back);}
            const char* word=app.drive().frameModel().status[0].text;assert(!word);     // Over the map, not on the frame.
            for(const skateboard::Action a:std::vector<skateboard::Action>{D::ButtonA,D::Primary,D::OpenSavedFiles}) {
                const Rect at=find(a);
                if(a==D::OpenSavedFiles)assert((at.w>0)==touchStatus);
                if(!at.w)continue;
                assert(at.w>=64 && at.h>=skateboard::buttonHeight);
                // All of it is off the map.
                if(a==D::OpenSavedFiles){assert(within(at,o.panel) && apart(at,o.counts));for(const Rect& r:{o.in,o.out,o.back,o.button,o.second})assert(apart(at,lookout::overTouch(o,r)));}
                else {assert(within(at,o.panel));all.push_back(at);}
            }
            {const auto* w=s.find("RECORDING");if(w){assert(within(w->box,o.panel));all.push_back(w->box);}}
            // The counts, the plan and the word, by where they are written.
            Rect counts{};
            for(const char* label:{"WI-FI","BLE","TIME","DISTANCE"}){const auto* w=s.find(label);assert(w);
                if(!counts.w)counts=w->box;else counts.h=w->box.y+w->box.h-counts.y;}
            counts.h+=7*lookout::overFigure(scale)+8;all.push_back(counts);
            if(app.drive().live().pace<lookout::wifidwell::Count){const auto* w=s.find("PLAN");const auto* name=s.find("BALANCE");assert(w && name);all.push_back({w->box.x,w->box.y,name->box.x+name->box.w-w->box.x,w->box.h});}
            for(std::size_t i=0;i<all.size();++i) {
                assert(within(all[i],{0,0,size.width,child.height}));
                for(std::size_t j=i+1;j<all.size();++j)if(!apart(all[i],all[j])) {
                    std::printf("%dx%d text %d: %d,%d %dx%d over %d,%d %dx%d\n",size.width,size.height,scale,all[i].x,all[i].y,all[i].w,all[i].h,all[j].x,all[j].y,all[j].w,all[j].h);assert(false);
                }
            }
            return s;
        };
        // Where everything is does not change with the words: for each size of text, all of it apart and in its own ground.
        for(const int scale:{1,2}) {
            const auto child=skateboard::navBarContent(size);const Rect whole{0,skateboard::chrome(size).header.h,child.width,child.height-skateboard::chrome(size).header.h};
            const auto o=lookout::overSmall(whole,scale);
            const std::vector<Rect> all{o.counts,o.in,o.out,o.back,o.status,o.plan,o.button,o.second};
            for(std::size_t i=0;i<all.size();++i){assert(within(all[i],i<4?o.map:o.panel));for(std::size_t j=i+1;j<all.size();++j)assert(apart(all[i],all[j]));}
            const std::vector<Rect> pressed{o.in,o.out,o.back,o.button,o.second};
            for(std::size_t i=0;i<pressed.size();++i)for(std::size_t j=i+1;j<pressed.size();++j)assert(apart(lookout::overTouch(o,pressed[i]),lookout::overTouch(o,pressed[j])));
            assert(o.files.h>=skateboard::buttonHeight && o.files.w>=88 && within(o.status,o.files) && within(o.files,whole));
        }
        {const auto s=check(false);assert(s.find("START") && s.find("POI") && !s.find("CHANNELS") && s.find("WHOLE") && s.find("READY"));}
        tap(find(D::Primary));assert(app.recording() && app.drive().mapShown());
        for(const auto stage:{Report::Starting,Report::WaitFix,Report::WaitDate,Report::WaitCard,Report::Collecting,Report::Recovering,Report::Writing}) {
            r.stage=stage;r.elapsed+=4000;r.metres+=9000;r.wifiRows+=30000;r.bleRows+=15000;app.driveReport(r);app.tick(now+=1000);quiet();
            {   // The same picture however it is cut into strips.
                struct Glass final : skateboard::Display {
                    std::vector<uint16_t> all;int wide;Glass(skateboard::Size z):all(static_cast<std::size_t>(z.width)*z.height),wide(z.width) {}
                    bool write(Rect a,const uint16_t* from) override {for(int y=0;y<a.h;++y)std::copy(from+y*a.w,from+(y+1)*a.w,all.begin()+(a.y+y)*wide+a.x);return true;}
                } glass(size);
                std::vector<uint16_t> strip(static_cast<std::size_t>(size.width)*13);skateboard::Renderer draw(strip.data(),strip.size());
                assert(draw.begin(app,size,app.theme(),13));while(draw.busy())assert(draw.step(glass)!=skateboard::Step::Retry);
                assert(glass.all==frame());
            }
            const auto s=check(false);assert(s.find("STOP") && !s.find("START") && s.find(app.drive().live().label()));
        }
        {   // The figures keep their size, whatever they come to: 210,000 rows, seven hours, 39 miles; and a hundred miles.
            const int figure=lookout::overFigure(app.theme().textScale);
            auto s=said();for(const char* value:{"210000","105000","7H 46M","39.1 mi"}){const auto* w=s.find(value);assert(w && w->scale==figure);}
            r.metres=200000;app.driveReport(r);s=said();const auto* w=s.find("124 mi");assert(w && w->scale==figure);
            r.metres=33900;app.driveReport(r);w=(s=said()).find("21.1 mi");assert(w && w->scale==figure);     // To the nearest, as 21.06 is.
            r.metres=160900;app.driveReport(r);assert(said().find("100 mi"));                               // 99.98: never a figure of eight.
            r.metres=8000;app.driveReport(r);assert(said().find("4.97 mi"));
        }
        // The map goes by once a second and nothing it is drawn with moves a button: the touch stays live, and a tap
        // made while it is being drawn is taken then.
        way.changed();app.beginFrame();app.endFrame();
        assert(app.tick(now+=1000) && app.refreshed().keepInput);app.beginFrame();app.endFrame();
        app.perform(D::ButtonA);assert(!app.refreshed().keepInput);app.beginFrame();app.endFrame();             // POI goes from the page until it is written.
        app.markResult(D::Mark::Logged);assert(app.tick(now+=1000) && !app.refreshed().keepInput);
        {   // By the run loop itself: a finger put down and lifted in the middle of a frame that follows a new place.
            struct Glass final : skateboard::Display {bool write(Rect,const uint16_t*) override {return true;}} glass;
            std::vector<uint16_t> strip(static_cast<std::size_t>(size.width)*8);
            skateboard::Runtime loop(app,size,strip.data(),strip.size());assert(loop.start());
            while(loop.busy())loop.step(now,glass);
            for(int i=0;i<4;++i){loop.step(now+=1000,glass);while(loop.busy())loop.step(now,glass);}
            way.changed();loop.step(now+=1000,glass);loop.step(now,glass);assert(loop.busy() && loop.inputReady());
            const Rect stop=find(D::Primary);const skateboard::Point at{stop.x+stop.w/2,stop.y+stop.h/2};
            loop.pointer({skateboard::PointerPhase::Down,at,input.generation()});loop.step(now,glass);
            loop.pointer({skateboard::PointerPhase::Up,at,input.generation()});
            assert(app.drive().page()==D::Stop && app.recording());                                        // STOP: one tap from the map, and it asks.
        }
        app.perform(D::No);assert(app.drive().mapShown() && app.recording());
        // The map by hand. It opens following, as close as there is; WHOLE is the whole drive, and ME is back again.
        {
            using View=lookout::manager::MapTrail::View;using lookout::OverBack;using lookout::OverIn;using lookout::OverOut;
            const auto& map=way.map();const auto third=[&] {const auto h=way.hand();return std::string(h.back?h.back:"");};
            const auto offMiddle=[&] {const auto g=map.ground();int x=0,y=0;map.at(route->last.north,route->last.east,x,y);return std::max(std::abs(x-g.x-g.w/2),std::abs(y-g.y-g.h/2));};
            const auto at=[&](View view,int zoom,const char* back,bool away) {
                app.tick(now+=1000);quiet();const auto h=way.hand();
                assert(way.mapped() && map.view()==view && (zoom<0 || map.zoom()==zoom) && third()==back && h.away==away);
                assert(h.in==(map.nextZoom(squares,1)>=0) && h.out==(map.nextZoom(squares,-1)>=0));check(false);
            };
            const int deepest=map.zoom();assert(!way.hand().in && way.hand().out);at(View::Following,deepest,"WHOLE",false);
            assert(!find(OverIn).w);                           // As close as there is: it takes no tap.
            tap(find(OverOut));at(View::Following,deepest-1,"ME",true);assert(offMiddle()<=1);
            tap(find(OverOut));at(View::Following,deepest-2,"ME",true);assert(offMiddle()<=1);
            for(int i=0;i<20 && way.hand().out;++i)tap(find(OverOut));assert(!way.hand().out && way.hand().in && offMiddle()<=1);
            tap(find(OverBack));at(View::Following,deepest,"WHOLE",false);
            tap(find(OverOut));tap(find(OverIn));at(View::Following,deepest,"WHOLE",false);              // Wider and closer again is where it was.
            tap(find(OverBack));assert(!way.following());at(View::Whole,-1,"ME",true);
            const int whole=map.zoom();
            if(way.hand().in){tap(find(OverIn));at(View::Around,whole+1,"ME",true);}
            tap(find(OverBack));at(View::Following,deepest,"WHOLE",false);
            // A finger on the map: the map goes with it to the pixel, either way and in any number of steps, and no button under it is pressed.
            const auto finger=[&](skateboard::PointerPhase phase,skateboard::Point p) {const auto did=app.dispatch({phase,p,input.generation()},true);if(did)app.perform(did);return did;};
            using Phase=skateboard::PointerPhase;
            const Rect ground=map.ground();const skateboard::Point from{ground.x+ground.w/2,ground.y+ground.h/2+20};
            assert(!finger(Phase::Down,from) && !finger(Phase::Move,{from.x+7,from.y-7}));at(View::Following,deepest,"WHOLE",false);  // Not far enough to be one.
            const auto under=map.placeAt(from.x,from.y);
            const auto held=[&](skateboard::Point p) {int x=0,y=0;map.at(under,x,y);return std::abs(x-p.x)<=1 && std::abs(y-p.y)<=1;};
            for(const skateboard::Point p:{skateboard::Point{from.x+20,from.y-9},{from.x-60,from.y-70},{from.x-33,from.y+41},{from.x+44,from.y-52}}) {
                assert(finger(Phase::Move,p)==D::PanTo && app.liveScroll(D::PanTo) && held(p) && map.view()==View::Around);
                assert(!finger(Phase::Move,p));                // A finger held still asks for nothing.
            }
            const Rect over=find(D::Primary);const skateboard::Point end{over.x+over.w/2,over.y+over.h/2};
            assert(finger(Phase::Move,end)==D::PanTo && held(end) && finger(Phase::Up,end)==D::PanEnd);
            assert(app.drive().mapShown() && held(end));at(View::Around,deepest,"ME",true);assert(!way.following());
            {   // The drive goes on and the map stays where it was put.
                const auto stays=map.placeAt(from.x,from.y);route->point(route->last.north*1e-6+0.0004,route->last.east*1e-6,false);way.changed();app.tick(now+=1000);
                const auto is=map.placeAt(from.x,from.y);assert(is.x==stays.x && is.y==stays.y);
            }
            tap(find(OverOut));at(View::Around,deepest-1,"ME",true);tap(find(OverIn));at(View::Around,deepest,"ME",true);
            // A second drag goes on from the first; one the touch lets go of leaves the map where it had come to.
            {const auto there=map.placeAt(from.x,from.y);finger(Phase::Down,from);finger(Phase::Move,{from.x-30,from.y});finger(Phase::Cancel,{from.x-30,from.y});int x=0,y=0;map.at(there,x,y);assert(std::abs(x-from.x+30)<=1 && std::abs(y-from.y)<=1);}
            tap(find(OverBack));at(View::Following,deepest,"WHOLE",false);assert(offMiddle()<=1);
            // Put down on a button it is no drag, wherever it goes.
            for(const auto what:{skateboard::Action(OverOut),skateboard::Action(D::Primary)}) {
                const Rect b=find(what);finger(Phase::Down,{b.x+b.w/2,b.y+b.h/2});assert(!finger(Phase::Move,from) && !finger(Phase::Up,from));at(View::Following,deepest,"WHOLE",false);
            }
            {   // By the run loop itself, with a frame in flight at every move: the last of them is what is on the glass, and a tap after it is taken.
                struct Glass final : skateboard::Display {bool write(Rect,const uint16_t*) override {return true;}} glass;
                std::vector<uint16_t> strip(static_cast<std::size_t>(size.width)*8);
                skateboard::Runtime loop(app,size,strip.data(),strip.size());assert(loop.start());const auto settle=[&] {for(int i=0;i<2000;++i)loop.step(now,glass);assert(!loop.busy());};
                settle();const auto held=map.placeAt(from.x,from.y);const auto g=input.generation();
                loop.pointer({Phase::Down,from,g});
                skateboard::Point p=from;for(int i=0;i<30;++i){p={from.x-2*i,from.y+i};loop.pointer({Phase::Move,p,g});loop.step(now,glass);}
                loop.pointer({Phase::Up,p,g});
                // Another before the last of it is drawn goes on from where that one ended.
                const skateboard::Point next{from.x+5,from.y-4};loop.pointer({Phase::Down,from,input.generation()});loop.pointer({Phase::Move,{from.x-9,from.y},input.generation()});loop.pointer({Phase::Move,next,input.generation()});loop.pointer({Phase::Up,next,input.generation()});
                settle();int x=0,y=0;map.at(held,x,y);assert(std::abs(x-(p.x+5))<=2 && std::abs(y-(p.y-4))<=2);
                const Rect back=find(OverBack);const skateboard::Point b{back.x+back.w/2,back.y+back.h/2};
                loop.pointer({Phase::Down,b,input.generation()});loop.pointer({Phase::Up,b,input.generation()});settle();assert(way.following() && !way.hand().away);
            }
            tap(find(OverBack));assert(!way.following());app.driveReport(r);app.tick(now+=1000);
        }
        {const auto g=input.generation();r.elapsed+=1;app.driveReport(r);assert(input.generation()==g);}       // A report after it lets no touch go.
        // The card taken out while the map shows: the channels, whole, and STOP still there; put back, the map again.
        app.driveMapThere(false);assert(app.tick(now+=1000));
        assert(!app.drive().mapShown() && find(D::OpenLowBand).w && find(D::Primary).w && !find(Way::Follow).w && !find(lookout::OverIn).w && said().find("STOP DRIVE"));
        app.driveMapThere(true);assert(app.tick(now+=1000) && app.drive().mapShown());
        // Ended: the finished drive over its way, its word a button to its files, SEND, and START for the next.
        tap(find(D::Primary));app.perform(D::Yes);assert(app.drive().waitingForFinish());
        r.stage=Report::Finishing;app.driveReport(r);app.tick(now+=1000);quiet();{const auto s=check(false);assert(s.find("FINISHING") && !find(D::Primary).w);}
        r.stage=Report::Partial;r.csv=23;r.track=38;r.uploadable=true;app.driveReport(r);app.tick(now+=1000);quiet();
        {const auto s=check(true);assert(app.drive().page()==D::Saved && (size.height>size.width?s.find("SAVED WITH GAPS >")!=nullptr:s.find("SAVED WITH") && s.find("GAPS >")) && s.find("SEND") && s.find("START"));}
        {   // It opens whole, with nothing to go back to until it has been looked at closer.
            using End=lookout::manager::MapTrail::End;using View=lookout::manager::MapTrail::View;
            way.end(End::Flag);app.tick(now+=1000);check(true);assert(!way.following() && way.map().view()==View::Whole && !way.hand().back);
            if(way.hand().in){tap(find(lookout::OverIn));app.tick(now+=1000);const auto s=check(true);assert(way.hand().away && s.find("WHOLE") && !s.find("ME"));
             tap(find(lookout::OverBack));app.tick(now+=1000);assert(way.map().view()==View::Whole && !way.hand().back);}
            way.end(End::Dot);app.tick(now+=1000);assert(way.following());way.end(End::Flag);app.tick(now+=1000);assert(!way.following());way.end(End::Dot);   // The next one goes: followed again.
        }
        tap(find(D::OpenSavedFiles));assert(app.child()==K::Files);
        app.perform(K::BarDrive);tap(find(D::ButtonA));assert(app.drive().page()==D::Upload);app.perform(D::No);
        tap(find(D::Primary));assert(app.recording() && app.drive().page()==D::Live && app.drive().mapShown());
        // The whole way: wherever a drive went, its start and its newest place are clear of everything laid over the map, for
        // every word the recording may have; and one no zoom holds is followed, not taken off the page.
        {
            way.follow(false);
            const Rect room=app.drive().wayRoom();const int scale=app.theme().textScale;
            const auto child=skateboard::navBarContent(size);const auto o=lookout::overSmall({0,room.y,child.width,child.height-room.y},scale);
            const double tooLong=skateboard::largePage(size)?240.0:60.0;     // A larger map holds a longer drive.
            int fitted=0,followed=0;
            for(int turn=0;turn<72;++turn)for(const double km:{0.05,0.4,2.0,5.0,12.0,tooLong}) {
                route->clear();
                for(int i=0;i<=60;++i) {
                    const double far=km*i/60/111.32,angle=turn*5*3.14159265358979/180;
                    route->point(0.5+far*std::cos(angle),0.5+far*std::sin(angle),false);
                }
                way.changed();app.tick(now+=1000);
                assert(way.mapped() && !way.following());
                const auto& map=way.map();const auto last=map.dot(map.dotCount()-1),begun=map.dot(0);
                if(map.view()==lookout::manager::MapTrail::View::Following) {
                    assert(km>=12.0);++followed;assert(said().find("DRIVE TOO LONG TO SHOW WHOLE"));
                    assert(std::abs(last.x-(room.x+room.w/2))<=1 && std::abs(last.y-(room.y+room.h/2))<=1);
                    continue;
                }
                ++fitted;assert(km<tooLong && !said().find("DRIVE TOO LONG TO SHOW WHOLE"));
                const Rect foot{room.x,room.y+room.h-lookout::overFoot(scale),room.w,lookout::overFoot(scale)};
                for(const Rect& box:{o.counts,o.in,o.out,o.back,o.panel,foot})for(const auto& d:{last,begun})
                    assert(d.x<box.x || d.x>=box.x+box.w || d.y<box.y || d.y>=box.y+box.h);
            }
            // A road straight on: where the way sits in the room changes with the zoom, and once more at most between two zooms.
            route->clear();int zoomWas=-1,moves=0,startX=0;
            for(int i=0;i<4000;++i) {
                route->point(0.5,0.5+i/111320.0,false);way.changed();app.tick(now+=1000);
                const auto& map=way.map();const int x=map.dot(0).x;
                if(map.zoom()!=zoomWas){zoomWas=map.zoom();moves=0;}
                else if(std::abs(x-startX)>4)++moves;
                startX=x;assert(moves<=1);
            }
            assert(fitted>=72*4 && followed>=72 && fitted+followed==72*6);
            // Not under a question: nothing is drawn for the map there, and nothing read.
            app.perform(D::Primary);assert(app.drive().page()==D::Stop && !app.drive().mapShown());
            way.changed();app.tick(now+=1000);quiet();way.changed();assert(!app.tick(now+=1));
            app.perform(D::No);assert(app.drive().mapShown());
            way.follow(true);app.tick(now+=1000);quiet();
        }
        // Another text size chosen in SETTINGS: what is touched goes with what is drawn.
        for(const uint8_t other:{uint8_t(1),uint8_t(2)}) {
            v.textSize=other;app.loadSettings(v);app.tick(now+=1000);quiet();check(false);
            {const Rect room=app.drive().wayRoom();assert(find(lookout::OverOut).h>=38 && room.h>0);}
        }
        // Turned round: laid out for the other shape before the next pass of the clock.
        const skateboard::Size other{size.height,size.width};app.resized(other);
        {Said s;app.paint(s,other,app.theme());assert(s.find(other.width==800?"STOP DRIVE":"STOP") && s.find("WHOLE") && (other.width>other.height && other.width<800?app.drive().wayRoom().w<other.width:app.drive().wayRoom().w==other.width));}
    }
    std::puts("handheld's DRIVE: a map with the card in and the channels without, both ways up, at every text size: pass");
    std::puts("manager drive report: the live states, the finished drive and its page: pass");
    return 0;
}
