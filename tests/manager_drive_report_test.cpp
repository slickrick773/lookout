// DRIVE's report on a board that follows a handheld's recording and keeps files of its own
// (src/manager_drive_report.h), and the page it is given to (src/drive_app.h with a way over it). Then the same page
// on a handheld, where the map is one of two pages and the channels the other (DriveApp::choice).
#include "arduino_names.h"
#include "lookout_app.h"
#include "manager_drive_report.h"
#include "manager_way.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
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
bool apart(skateboard::Rect a,skateboard::Rect b) {const auto both=skateboard::intersect(a,b);return both.w<=0 || both.h<=0;}
bool within(skateboard::Rect a,skateboard::Rect room) {return a.x>=room.x && a.y>=room.y && a.x+a.w<=room.x+room.w && a.y+a.h<=room.y+room.h;}
DriveReporter::In heard(bool says,bool fixed=true,bool dated=true,int8_t card=1) {
    DriveReporter::In in;in.hand=true;in.says=says;in.fixed=fixed;in.dated=dated;in.card=card;in.cardNow=1;
    return in;
}
}
int main() {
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
    // The handheld's two pages, both ways up and at every text size SETTINGS has: automatic, small and large.
    using K=lookout::LookoutApp;using D=lookout::DriveApp;using Way=lookout::manager::Way;using skateboard::Rect;
    for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480}})for(uint8_t text=0;text<3;++text) {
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
        assert(!app.drive().mapShown() && !find(D::ShowMap).w && !find(D::ShowChannels).w && !find(Way::Follow).w && find(D::Primary).w && find(D::OpenLowBand).w);
        assert(frame()==without);
        // A map: DRIVE is on it, and the channels are a tap away and the map a tap from them.
        app.driveMapThere(true);app.tick(now+=1000);
        assert(app.drive().mapShown() && way.mapped() && find(Way::Follow).w && find(D::ShowChannels).w && !find(D::ShowMap).w && !find(D::OpenLowBand).w);
        tap(find(D::ShowChannels));app.tick(now+=1000);
        {const Rect map=find(D::ShowMap),poi=find(D::ButtonA);
         assert(!app.drive().mapShown() && map.w>=skateboard::buttonWidths[0] && map.h>=skateboard::buttonHeight && apart(map,poi) && poi.w);
         assert(find(D::OpenLowBand).w && find(D::OpenHighBand).w && find(D::Primary).w && !find(Way::Follow).w && !find(D::ShowChannels).w);
         const auto s=said();for(const char* word:{"MAP","POI","NETWORKS BY CH","START DRIVE","WI-FI","BLE","TIME"})assert(s.find(word));}
        // What was chosen holds: by another page, and by the card taken out and put back.
        app.perform(K::BarHome);app.perform(K::BarDrive);app.tick(now+=1000);assert(!app.drive().mapShown());
        app.driveMapThere(false);assert(!find(D::ShowMap).w && find(D::OpenLowBand).w);assert(app.tick(now+=1000));
        assert(frame()==without);
        app.driveMapThere(true);assert(!app.drive().mapShown() && find(D::ShowMap).w);
        tap(find(D::ShowMap));app.tick(now+=1000);assert(app.drive().mapShown());
        // Everything over the map, for every word the recording can say: on the screen, clear of each other, of a
        // notice, of the way's own button and foot, and of the middle, where the person is; and nothing cut.
        const auto check=[&](bool touchStatus) {
            const auto s=said();
            const auto child=skateboard::navBarContent(size);const Rect room=app.drive().wayRoom();
            assert(room.w==child.width && room.y+room.h==child.height);
            const int scale=app.theme().textScale;
            const Rect middle{room.x+room.w/2-32,room.y+room.h/2-32,64,64},notice=skateboard::bannerBounds(size);
            const int footWide=242,foot=lookout::overFoot(scale);
            const Rect wayFoot{room.x+(room.w-footWide)/2,room.y+room.h-foot,footWide,foot};
            std::vector<Rect> all{middle,notice,wayFoot,find(Way::Follow)};
            const char* word=app.drive().frameModel().status[0].text;assert(!word);     // Over the map, not on the frame.
            for(const skateboard::Action a:std::vector<skateboard::Action>{D::ShowChannels,D::ButtonA,D::Primary,D::OpenSavedFiles}) {
                const Rect at=find(a);
                if(a==D::ShowChannels)assert(at.w);
                if(a==D::OpenSavedFiles)assert((at.w>0)==touchStatus);
                if(at.w){assert(at.w>=skateboard::buttonWidths[0] && at.h>=skateboard::buttonHeight);all.push_back(at);}
            }
            assert(all[3].w>=skateboard::buttonWidths[0] && all[3].h>=skateboard::buttonHeight);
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
        // The word's own box is worked out where its letters are known (overSmall): the longest there are, with and without a button under it.
        for(const char* word:{"READY","RECORDING","AUTO COLLECTING","AUTO REINSERT CARD","NO FILES SAVED","SAVED WITH GAPS >"})for(const bool opens:{false,true})for(const bool button:{false,true})for(const char* second:{"POI","SEND"}) {
            const int scale=app.theme().textScale,letters=static_cast<int>(std::strlen(word));const Rect room=app.drive().wayRoom();
            const auto o=lookout::overSmall(room,scale,second,letters,opens,button);
            const Rect middle{room.x+room.w/2-32,room.y+room.h/2-32,64,64},follow=find(Way::Follow);
            std::vector<Rect> all{o.channels,o.second,o.plan,o.counts,o.status,middle,follow};if(button)all.push_back(o.button);
            for(std::size_t i=0;i<all.size();++i){assert(within(all[i],room));for(std::size_t j=i+1;j<all.size();++j)assert(apart(all[i],all[j]));}
            // One width, and one right edge, for all that stands at the right; a word too long for it alone has more.
            const int wide=lookout::overRight(second,scale),end=room.x+room.w-6;
            for(const Rect& one:{o.second,o.plan,o.button})assert(one.x+one.w==end && one.w==wide);
            assert(o.status.x+o.status.w==end && (o.status.w==wide || letters>9));
            if(size.height>size.width)assert(o.channels.w==wide && o.channels.x+o.channels.w==end);
            assert(o.statusScale>=1 && letters*6*o.statusScale+(o.statusMark?6*o.statusScale:0)<=o.status.w-2*o.statusScale && (letters>8 || o.statusMark) && (!opens || (o.status.w>=skateboard::buttonWidths[0] && o.status.h>=skateboard::buttonHeight)));
        }
        {const auto s=check(false);assert(s.find("START") && s.find("POI") && s.find("CHANNELS") && s.find("FOLLOW") && s.find("READY"));}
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
        // The way's own button, and the channels do not have the page drawn again from behind the map.
        tap(find(Way::Follow));assert(!way.following());app.driveReport(r);app.tick(now+=1000);
        {const auto g=input.generation();r.elapsed+=1;app.driveReport(r);assert(input.generation()==g);}       // A report after it lets no touch go.
        // The card taken out while the map shows: the channels, whole, and STOP still there; put back, the map again.
        app.driveMapThere(false);assert(app.tick(now+=1000));
        assert(!app.drive().mapShown() && !find(D::ShowMap).w && find(D::OpenLowBand).w && find(D::Primary).w && !find(Way::Follow).w && said().find("STOP DRIVE"));
        app.driveMapThere(true);assert(app.tick(now+=1000) && app.drive().mapShown());
        // Ended: the finished drive over its way, its word a button to its files, SEND, and START for the next.
        tap(find(D::Primary));app.perform(D::Yes);assert(app.drive().waitingForFinish());
        r.stage=Report::Finishing;app.driveReport(r);app.tick(now+=1000);quiet();{const auto s=check(false);assert(s.find("FINISHING") && !find(D::Primary).w);}
        r.stage=Report::Partial;r.csv=23;r.track=38;r.uploadable=true;app.driveReport(r);app.tick(now+=1000);quiet();
        {const auto s=check(true);assert(app.drive().page()==D::Saved && s.find("SAVED WITH GAPS >") && s.find("SEND") && s.find("START"));}
        tap(find(D::ShowChannels));assert(app.drive().page()==D::Saved && find(D::ShowMap).w && said().find("SAVED WITH GAPS >"));
        tap(find(D::ShowMap));tap(find(D::OpenSavedFiles));assert(app.child()==K::Files);
        app.perform(K::BarDrive);tap(find(D::ButtonA));assert(app.drive().page()==D::Upload);app.perform(D::No);
        tap(find(D::Primary));assert(app.recording() && app.drive().page()==D::Live && app.drive().mapShown());
        // The whole way: wherever a drive went, its start and its newest place are clear of everything laid over the map, for
        // every word the recording may have; and one no zoom holds is followed, not taken off the page.
        {
            way.follow(false);
            const Rect room=app.drive().wayRoom();const int scale=app.theme().textScale;
            const Rect ways{room.x+6,room.y+lookout::overDrop(room)+6,lookout::overColumn(scale),lookout::overHigh(scale)};
            int fitted=0,followed=0;
            for(int turn=0;turn<72;++turn)for(const double km:{0.05,0.4,2.0,5.0,12.0,60.0}) {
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
                ++fitted;assert(km<60.0 && !said().find("DRIVE TOO LONG TO SHOW WHOLE"));
                for(int letters=1;letters<=27;++letters)for(const bool opens:{false,true})for(const char* second:{"POI","SEND"}) {
                    const auto o=lookout::overSmall(room,scale,second,letters,opens,true);
                    const Rect foot{room.x,room.y+room.h-lookout::overFoot(scale),room.w,lookout::overFoot(scale)};
                    for(const Rect& box:{o.channels,o.second,o.plan,o.counts,o.status,o.button,ways,foot})for(const auto& d:{last,begun})
                        assert(d.x<box.x || d.x>=box.x+box.w || d.y<box.y || d.y>=box.y+box.h);
                }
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
            assert(find(D::ShowChannels).w==lookout::overWide("CHANNELS",other) && find(Way::Follow).w==lookout::overColumn(other));
        }
        // Turned round: laid out for the other shape before the next pass of the clock.
        const skateboard::Size other{size.height,size.width};app.resized(other);
        {Said s;app.paint(s,other,app.theme());assert(s.find("STOP") && s.find("FOLLOW") && app.drive().wayRoom().w==other.width);}
    }
    std::puts("handheld's DRIVE: a map and the channels one tap apart, both ways up, at every text size: pass");
    std::puts("manager drive report: the live states, the finished drive and its page: pass");
    return 0;
}
