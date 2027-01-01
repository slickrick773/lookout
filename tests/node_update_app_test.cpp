// SETTINGS > NODE UPDATE at the desk: made-up counts and builds only.
#include "node_update_app.h"
#include "skateboard/slick.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace skateboard;
using namespace lookout;
using A=NodeUpdateApp;
namespace {
struct Labels final : Painter {
    int cut=0,count=0;char seen[128][40]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<128)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used)++cut;
    }
    bool has(const char* l) const {for(int i=0;i<count && i<128;++i)if(!std::strcmp(seen[i],l))return true;return false;}
};
}
int main() {
    for(Size whole:{Size{480,320},Size{320,480}}) {
        const Size size=navBarContent(whole);
        Input input;A app(input,size);app.hosted(true);
        assert(app.valid() && app.check());
        auto value=[&](const char* label){
            const auto& m=app.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.rows[i].label,label))return std::string(m.rows[i].value);
            return std::string("(no such row)");
        };
        // What is happening has the whole width of its row, NOW under it, and is never drawn small.
        auto nowRow=[&]{const auto& m=app.listModel();for(std::size_t i=0;i<m.count;++i)if(m.rows[i].subtitle && !std::strcmp(m.rows[i].subtitle,"NOW"))return std::string(m.rows[i].label);return std::string();};
        auto painted=[&]{Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l;};
        // The small line under a row: for an image, which of the firmware's and the card's it is.
        auto under=[&](const char* label){
            const auto& m=app.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.rows[i].label,label))return std::string(m.rows[i].subtitle?m.rows[i].subtitle:"");
            return std::string("(no such row)");
        };

        // From SETTINGS: what it is about, and START. Nothing has started until START is tapped.
        app.open();
        assert(value("NODES")=="BUILD 11 AND UP" && value("IMAGES")=="FIRMWARE OR CARD" && value("RECORDING")=="(no such row)");
        assert(painted().has("START") && app.wantsStart()==0 && app.wantsStop()==0);
        app.perform(SectionApp::RowBase);assert(app.wantsStart()==0);                      // A row is not a button.
        app.perform(SectionApp::Primary);assert(app.wantsStart()==1 && app.wantsStop()==0);
        // While a recording is on, START does nothing and the page says why.
        A::View view;view.recording=true;app.view(view);
        assert(value("RECORDING")=="STOP IT FIRST");painted();
        app.perform(SectionApp::Primary);assert(app.wantsStart()==1);
        assert(app.tick(2000) && !app.tick(4000));                                         // Drawn again once for a change, and not after.

        // Started to update: the images as found, the counts, what is happening, and STOP.
        view=A::View{};view.running=true;app.view(view);
        assert(value("XIAO IMAGE")=="CHECKING" && value("DONGLE IMAGE")=="CHECKING" && nowRow()=="STARTING" && value("NODES HEARD")=="0");
        assert(value("NEED USB")=="(no such row)" && value("FAILED")=="(no such row)" && value("LAST FAILURE")=="(no such row)");
        assert(painted().has("STOP"));
        view.image[0]=A::Image::Good;view.build[0]=11;view.image[1]=A::Image::None;
        view.counts.heard=19;view.counts.kept=7;view.counts.current=1;view.counts.toDo=8;view.counts.tooOld=2;view.counts.noImage=1;view.counts.failed=1;
        view.now=A::Now::Fetching;view.percent=62;view.lastFailure=nodeupdate::link::NotJoined;
        app.view(view);
        assert(value("XIAO IMAGE")=="BUILD 11" && value("DONGLE IMAGE")=="NONE" && nowRow()=="FETCHING 62 %");
        // Where each image is from, under it; nothing under one that is nowhere.
        assert(under("XIAO IMAGE").empty() && under("DONGLE IMAGE").empty());
        view.from[0]=nodepack::From::Firmware;app.view(view);
        assert(value("XIAO IMAGE")=="BUILD 11" && under("XIAO IMAGE")=="IN THE FIRMWARE" && under("DONGLE IMAGE").empty());
        assert(painted().has("IN THE FIRMWARE"));
        view.other[0]=A::Image::None;app.view(view);assert(under("XIAO IMAGE")=="IN THE FIRMWARE");
        // The firmware's is offered and the card holds one too: an older build, or a file that is no good.
        view.other[0]=A::Image::Good;view.otherBuild[0]=10;app.view(view);assert(under("XIAO IMAGE")=="IN THE FIRMWARE. CARD: BUILD 10");
        view.other[0]=A::Image::NotSigned;app.view(view);assert(under("XIAO IMAGE")=="IN THE FIRMWARE. CARD: NOT SIGNED");
        // The card's is the later one, or the only one.
        view.from[0]=nodepack::From::Card;view.build[0]=12;view.other[0]=A::Image::Good;view.otherBuild[0]=11;app.view(view);
        assert(value("XIAO IMAGE")=="BUILD 12" && under("XIAO IMAGE")=="ON THE CARD. FIRMWARE: BUILD 11");
        view.other[0]=A::Image::None;app.view(view);assert(under("XIAO IMAGE")=="ON THE CARD");
        // Neither is good: the word is the card's, and the page says so.
        view.image[1]=A::Image::BadFile;view.from[1]=nodepack::From::Card;view.other[1]=A::Image::NotTheSame;app.view(view);
        assert(value("DONGLE IMAGE")=="BAD FILE" && under("DONGLE IMAGE")=="ON THE CARD. FIRMWARE: NOT THE SAME");
        painted();
        view.build[0]=11;view.image[1]=A::Image::None;view.from[1]=nodepack::From::Nowhere;view.other[1]=A::Image::Checking;app.view(view);
        // The S31's row only when the card holds something for it.
        assert(value("S31 IMAGE")=="(no such row)");
        view.image[2]=A::Image::Good;view.build[2]=3101;app.view(view);assert(value("S31 IMAGE")=="BUILD 3101");
        view.image[2]=A::Image::NotSigned;app.view(view);assert(value("S31 IMAGE")=="NOT SIGNED");
        view.image[2]=A::Image::None;view.build[2]=0;app.view(view);assert(value("S31 IMAGE")=="(no such row)");
        assert(value("NODES HEARD")=="19" && value("UPDATED")=="7" && value("UP TO DATE")=="1" && value("TO DO")=="8");
        assert(value("NEED USB")=="2" && value("NO IMAGE")=="1" && value("FAILED")=="1" && value("LAST FAILURE")=="NOT JOINED");
        painted();
        // Every word the page can say fits, at the largest numbers it can show.
        view.counts.heard=view.counts.kept=view.counts.current=view.counts.toDo=view.counts.tooOld=view.counts.noImage=view.counts.failed=255;view.build[0]=view.build[1]=65535;view.percent=100;
        for(const A::Image image:{A::Image::Checking,A::Image::None,A::Image::BadFile,A::Image::NotTheSame,A::Image::NotSigned,A::Image::Good})
            for(const A::Now now:{A::Now::Starting,A::Now::NoCard,A::Now::NoImages,A::Now::NoRadio,A::Now::Waiting,A::Now::Offering,A::Now::Fetching,A::Now::Restarting,A::Now::OnTrial,A::Now::AllDone})
                for(const uint8_t why:{uint8_t(nodeupdate::link::WentBack),uint8_t(nodeupdate::link::BadSignature),uint8_t(nodeupdate::link::TooLarge),uint8_t(nodeupdate::link::NotJoined),
                                       uint8_t(nodeupdate::link::NotFetched),uint8_t(nodeupdate::link::NotTheSame),uint8_t(nodeupdate::link::NotWritten),uint8_t(nodeupdate::Run::NoAnswer),uint8_t(nodeupdate::Run::NoWord)}) {
                    // Under each image the longest line there is: one from the firmware, one from the card, the other's word beside it.
                    view.image[0]=view.image[1]=image;view.now=now;view.lastFailure=why;
                    view.from[0]=nodepack::From::Firmware;view.from[1]=nodepack::From::Card;view.other[0]=view.other[1]=image;view.otherBuild[0]=view.otherBuild[1]=65535;
                    app.view(view);
                    assert(app.check() && A::failureText(why)[0] && !nowRow().empty() && nowRow().size()<=22);
                    assert(under("XIAO IMAGE").size()<40 && under("DONGLE IMAGE").size()<40);
                    for(int scroll=0;scroll<3;++scroll){painted();app.perform(SectionApp::DragTo);}
                }
        assert(!A::failureText(0)[0]);
        app.perform(SectionApp::Primary);assert(app.wantsStop()==1 && app.wantsStart()==1);
        // A board that stays up to update, the 4.3 inch manager: its first page says what stops meanwhile and
        // nothing of a restart; a run that ended by itself shows what came of it, and OK where STOP was.
        view=A::View{};view.stays=true;app.view(view);
        assert(value("MEANWHILE")=="NO MANAGING" && value("NODES")=="BUILD 11 AND UP");
        {const auto l=painted();assert(l.has("START") && l.has("NOTHING IS RECORDED") && !l.has("THIS 3.5\" HANDHELD RESTARTS"));}
        view.running=true;view.now=A::Now::Offering;app.view(view);
        {const auto l=painted();assert(l.has("STOP") && !l.has("OK"));}
        view.over=true;view.now=A::Now::AllDone;view.counts.heard=3;view.counts.kept=3;app.view(view);
        assert(nowRow()=="ALL DONE" && value("UPDATED")=="3");
        {const auto l=painted();assert(l.has("OK") && !l.has("STOP"));}
        app.perform(SectionApp::Primary);assert(app.wantsStop()==2 && app.wantsStart()==1);    // OK is told to the board as STOP is.
        view=A::View{};app.view(view);assert(value("MEANWHILE")=="NO SCANNING");                 // And a handheld's page is as it was.
        std::printf("node update page at %dx%d: the page from settings, START held while recording, counts, where each image is from and every word shown; no label cut off\n",whole.width,whole.height);
    }
}
