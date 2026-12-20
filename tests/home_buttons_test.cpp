// The landing page's buttons, by touch, and the one set of sizes every button comes from.
#include "lookout_app.h"
#include "network_tracker.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
using namespace skateboard;using K=lookout::LookoutApp;using D=lookout::DriveApp;using Report=lookout::DriveReport;using S=lookout::NetworkTracker::Sighting;
int main() {
    // The least width its words fit; a row shares the widest; a hidden one takes no room; too many share the band.
    assert(buttonWidth("ACK ALL")==96 && buttonWidth("SEND ALL")==148 && buttonWidth("START DRIVE")==148 && buttonWidth("DELETE OLD LOGS")==200);
    const Rect band{8,390,304,36};
    const ControlModel row[]={{"POI",1},{"GONE",2,Availability::Hidden},{"SEND ALL",3}};
    const Rect a=buttonBounds(band,row,3,0,8),c=buttonBounds(band,row,3,2,8);
    assert(a.w==148 && c.w==148 && a.h==36 && a.x==8 && c.x==164 && a.y==390);
    const ControlModel many[]={{"START DRIVE",1},{"SEND ALL",2},{"POI",3}};
    for(std::size_t i=0;i<3;++i){const Rect r=buttonBounds(band,many,3,i,8);assert(r.w==96 && r.x>=band.x && r.x+r.w<=band.x+band.w);}

    static const lookout::recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"}};static const lookout::recon::Watchlist list{entries,1};
    const S heard[]={{{0x0A,0x0B,0x0C,0,0,4},"CAM 4",11,20,1,-49},{{0x0A,0x0B,0x0C,0,0,5},"",149,80,1,-72}};
    for(const Size size:{Size{480,320},Size{320,480}}) {
        auto tracker=std::make_unique<lookout::NetworkTracker>();tracker->watch(&list);assert(tracker->pass(heard,2,0));
        Input input;K app(input,size,{&tracker->store(),&tracker->pins(),nullptr,nullptr,&list});assert(app.valid());
        lookout::SettingsApp::Values v;v.portrait=size.height>size.width;app.loadSettings(v);
        uint32_t now=2000;app.tick(now);
        while(app.alertShowing())app.perform(K::DismissAlert);
        // Where a button is: found by what it does, as a finger would find it by its place.
        const auto find=[&](Action wanted)->Rect {
            Rect box{};
            for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(app.hits(size).at({x,y})==wanted) {
                if(!box.w)box={x,y,1,1};
                box.w=std::max(box.w,x-box.x+1);box.h=y-box.y+1;
            }
            return box;
        };
        const auto tap=[&](Rect r){const Point at{r.x+r.w/2,r.y+r.h/2};const auto g=input.generation();
            for(const auto phase:{PointerPhase::Down,PointerPhase::Up})if(const Action did=app.dispatch({phase,at,g},true))app.perform(did);};
        assert(!find(K::HomePoi).w && !find(K::HomeDrive).w);                         // No card, no drive: shown, but nothing to tap.
        Report report;report.stage=Report::Ready;report.card=1;app.driveReport(report);
        const Rect poi=find(K::HomePoi),rec=find(K::HomeDrive),ack=find(K::HomeAck);
        for(const Rect r:{poi,rec,ack})assert(r.w==buttonWidths[0] && r.h==buttonHeight);
        // ACK ALL, REC, POI in that order: across when upright, down the side when on its side.
        assert((ack.y==poi.y && ack.x<rec.x && rec.x<poi.x) || (ack.x==poi.x && ack.y<rec.y && rec.y<poi.y));
        tap(poi);assert(app.poiMarks()==1 && !find(K::HomePoi).w && app.child()==K::None);  // One at a time.
        app.markResult(D::Mark::Logged);assert(app.notices().size()==1 && !std::strcmp(app.notices().front().title,"POI") && !std::strcmp(app.notices().front().message,"SAVED"));
        app.perform(K::DismissAlert);assert(find(K::HomePoi).w);
        tap(poi);app.markResult(D::Mark::Failed);assert(!std::strcmp(app.notices().front().message,"NOT SAVED"));app.perform(K::DismissAlert);
        assert(app.alerts().unseen()==2);tap(ack);assert(app.alerts().unseen()==0 && !find(K::HomeAck).w);
        {const Rect still=find(K::HomeDrive);assert(still.x==rec.x && still.y==rec.y);}                                   // The alerts went; the buttons stayed where they were.
        tap(rec);assert(app.recording() && app.child()==K::None);
        tap(find(K::HomeDrive));assert(app.recording() && app.child()==K::Drive && app.drive().page()==D::Stop);   // It asks before a drive ends.
        app.perform(D::No);assert(app.recording());
    }
    std::printf("home buttons: POI, REC, STOP and ACK ALL work by touch; one set of sizes\n");
}
