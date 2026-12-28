// DRIVE's report on a board that follows a handheld's recording and keeps files of its own
// (src/manager_drive_report.h), and the page it is given to (src/drive_app.h with a way over it).
#include "lookout_app.h"
#include "manager_drive_report.h"
#include <cassert>
#include <cstdio>
#include <cstring>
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
        auto other=heard(false);other.cardNow=2;assert(!r.step(other,files,shown).uploadable);   // and of another card, or the same one put back.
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
    std::puts("manager drive report: the live states, the finished drive and its page: pass");
    return 0;
}
