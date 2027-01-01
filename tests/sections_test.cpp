// The alerts and status sections, driven through the run loop.
#include "alerts_app.h"
#include "status_app.h"
#include "files_app.h"
#include "manager_upload.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace skateboard;
using namespace lookout;
using S=SectionApp;
namespace {
Point middle(Rect r){return {r.x+r.w/2,r.y+r.h/2};}
struct Labels final : Painter {
    int cut=0,count=0,shrunk=0;char seen[96][48]{};int scales[96]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<96){std::snprintf(seen[count],sizeof seen[count],"%s",label);scales[count]=scale;}
        ++count;const int used=fitScale(r,label,scale);if(used<scale)++shrunk;
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut off: \"%s\" in %dx%d\n",label,r.w,r.h);}
    }
    int scaleOf(const char* label) const {for(int i=0;i<count && i<96;++i)if(!std::strcmp(seen[i],label))return scales[i];return 0;}
    bool has(const char* label) const {for(int i=0;i<count && i<96;++i)if(!std::strcmp(seen[i],label))return true;return false;}
};
struct NullDisplay final : Display {bool write(Rect,const uint16_t*) override {return true;}};

// One section under the run loop, with the taps a person would make.
struct Bench {
    explicit Bench(Size s):size(s){}
    Size size;Input input;NullDisplay display;uint16_t strip[480*8]{};uint32_t now=0;
    S* app=nullptr;Runtime* runtime=nullptr;
    // Send an action as a control would, for a row that is scrolled out of reach.
    void act(Action action){runtime->apply(action);settle();}
    void settle(){for(int i=0;runtime->busy();++i){assert(i<400);runtime->step(now,display);}}
    void use(S& a,Runtime& r){app=&a;runtime=&r;assert(a.valid() && r.start());settle();}
    void tap(Rect r){const auto g=input.generation();runtime->pointer({PointerPhase::Down,middle(r),g});runtime->pointer({PointerPhase::Up,middle(r),g});settle();}
    void dragUp(bool down=false,int by=0){                  // `by` pixels, or the whole page.
        const auto r=app->scrollViewport();const auto g=input.generation();
        Point start{r.x+r.w/2,r.y+r.h-5},end{start.x,by?start.y-by:r.y+5};if(down)std::swap(start,end);
        runtime->pointer({PointerPhase::Down,start,g});
        runtime->pointer({PointerPhase::Move,end,g});settle();
        runtime->pointer({PointerPhase::Up,end,g});settle();
    }
    void beat(){now+=2000;runtime->step(now,display);settle();}
    Rect at(Rect r){r.x+=app->origin().x;r.y+=app->origin().y;return r;}
    Rect row(std::size_t i){return at(app->list().rowControl(app->contentSize(),i).rect);}
    Rect setting(std::size_t i){return at(app->settingsList().rowLayout(app->contentSize(),i).row);}
    Rect plus(std::size_t i){return at(app->settingsList().rowLayout(app->contentSize(),i).plus);}
    Rect tab(std::size_t i){return app->frame().tabControl(size,i).rect;}
    Rect chip(){return app->frame().chipControl(size).rect;}
    Rect primary(){return app->frame().primaryControl(size).rect;}
    Rect detailButton(std::size_t i){return at(app->detail().footerControl(app->contentSize(),i).rect);}
    Rect alertButton(std::size_t i){return at(static_cast<AlertsApp*>(app)->card().footerControl(app->contentSize(),i).rect);}
    Rect cardButton(std::size_t i){return at(app->cards().footerControl(app->contentSize(),i).rect);}
    Rect answer(std::size_t i){return at(app->dialog().control(app->contentSize(),i).rect);}
    void key(const char* label){
        for(std::size_t i=0;;++i){const auto c=app->keyboard().keyControl(app->contentSize(),i);assert(c.action);
            if(!std::strcmp(c.label,label)){tap(at(c.rect));return;}}
    }
    // Paint the page, and insist that every model is well formed and no label is cut off.
    Labels drawn(){Labels l;app->paint(l,size,app->theme());assert(l.cut==0 && app->check());return l;}
};
}
int main() {
    for(Size size:{Size{480,320},Size{320,480}}) {
        // Historical signal bars and age labels fit without shrinking, in both orientations.
        {
            Bench b(navBarContent(size));AlertsApp app(b.input,b.size);app.hosted(true);
            AlertsApp::LiveAlert a{};a.key=1;a.kind="BLE";a.evidence=2;a.signal=-57;a.lastSeconds=557;
            std::snprintf(a.name,sizeof a.name,"BENCH TAG");std::snprintf(a.why,sizeof a.why,"FIND MY TAG");
            a.heardAtMs=1000;app.huntClock(558000);
            app.live(&a,1);Runtime runtime(app,b.size,b.strip,480*8);b.use(app,runtime);
            // The product paints hosted sections with its full-screen theme (scale 2),
            // not the smaller standalone section theme. This caught the board regression.
            const auto productTheme=skateboard::sized(skateboard::slick,size);
            Labels productLabels;app.paint(productLabels,b.size,productTheme);
            assert(productLabels.scaleOf("FIND MY TAG")==productTheme.textScale);
            assert(productLabels.scaleOf("NOT RECENT 9m HIGH BLE")==1);
            assert(app.listModel().rowLines==skateboard::denseListRows);
            const auto labels=b.drawn();assert(labels.shrunk==0);
            assert(labels.scaleOf("NOT RECENT 9m HIGH BLE")==1);
            assert(labels.scaleOf("FIND MY TAG")==app.theme().textScale);
            assert(labels.has("NOT RECENT 9m HIGH BLE") && !labels.has("BARS = LAST SIGNAL"));
            assert(!labels.has("-57dBm") && app.listModel().rows[0].signalBars==4);
            assert(app.listModel().rows[0].signalRole==Role::Muted && !app.listModel().rows[0].caption);   // Two lines, never three.
            assert(productLabels.cut==0 && productLabels.shrunk==0);
            assert(app.listModel().rows[0].mark==Role::Danger); // Severity is independent of signal.
            b.tap(b.row(0));const auto detail=b.drawn();assert(detail.shrunk==0);
            // The card: what it is, its level, how strong, and that it was not heard lately.
            assert(detail.scaleOf("-57 dBm")==app.theme().textScale+(size.height>size.width?1:0) && detail.scaleOf("9m AGO")==app.theme().textScale);
            assert(size.width>size.height || detail.scaleOf("NOT RECENT")==app.theme().textScale);
            assert(detail.has("HIGH") && detail.has("DETAILS") && detail.has("FIND") && detail.has("ACK") && app.cardModel().bars==4);
            assert(lookout::thingFor(app.cardModel().what,app.cardModel().name).emblem==lookout::emblem::Tag);
            // Behind DETAILS, every fact; the arrow leads back to the card.
            b.tap(b.alertButton(0));assert(app.page()==AlertsApp::More);const auto facts=b.drawn();assert(facts.shrunk==0);
            {const auto& d=app.detailModel();const char* want[]={"NAME","KIND","ADDRESS","","VENDOR","STATE","LAST HEARD","LAST SIGNAL","STRONGEST","FIRST","EVIDENCE","REASON"};
             assert(d.count==sizeof want/sizeof want[0]);for(std::size_t i=0;i<d.count;++i)assert(!std::strcmp(d.fields[i].label,want[i]));
             assert(!std::strcmp(d.fields[5].value,"NOT RECENT") && !std::strcmp(d.fields[6].value,"9m AGO") && !std::strcmp(d.fields[7].value,"-57 dBm"));}
            b.tap(b.chip());assert(app.page()==AlertsApp::Alert);
            app.live(nullptr,0);
            assert(b.drawn().has("NO LONGER HEARD") && !b.drawn().has("FIND"));
            assert(!std::strcmp(app.frameModel().title,a.why));
            // GAP 127 is unavailable, not a strongest signal or full bar display.
            a.signal=skateboard::core::unavailableBleSignal;
            app.live(&a,1);app.open(AlertsApp::Alerts);
            assert(app.listModel().rows[0].signalBars==-1);
            b.tap(b.row(0));Labels unavailable;app.paint(unavailable,b.size,productTheme);
            assert(unavailable.has("NO SIGNAL") && !unavailable.has("127 dBm"));
            assert(unavailable.scaleOf("NO SIGNAL")==productTheme.textScale);
            b.tap(b.alertButton(1));const auto noHunt=b.drawn();
            assert(noHunt.has("SIGNAL LOST") && !noHunt.has("127 dBm"));
            a.signal=-57;app.live(&a,1);app.open(AlertsApp::Alerts);
            // Whatever the number of alerts, the last one scrolls clear of ACK ALL and can be tapped.
            for(std::size_t many=1;many<=24;++many) {
                std::array<AlertsApp::LiveAlert,24> full{};
                for(std::size_t i=0;i<many;++i){full[i]=a;full[i].key=static_cast<uint32_t>(100+many*30+i);}
                app.live(full.data(),many);app.open(AlertsApp::Alerts);
                assert(app.frameModel().hasFooter());
                for(int i=0;i<6;++i)b.dragUp();
                const auto l=app.list().layout(app.contentSize());const auto port=app.scrollViewport();assert(l.visible);
                const Rect last=b.at(l.rows[l.visible-1]);assert(last.y>=port.y && last.y+last.h<=port.y+port.h);
                assert(port.y+port.h<=app.frame().layout(size).footer.y || port.y+port.h<=app.frame().layout(b.size).footer.y);
                b.tap(last);assert(app.page()==AlertsApp::Alert && app.selected()==many-1);
            }
            app.live(&a,1);app.open(AlertsApp::Alerts);
            // Maximum field lengths and a long age, within the actual hosted viewport.
            AlertsApp::LiveAlert longEntry=a;std::snprintf(longEntry.why,sizeof longEntry.why,"ABCDEFGHIJKLMN");
            longEntry.lastSeconds=65535;
            longEntry.heardAtMs=1000;app.huntClock(65536000);
            app.live(&longEntry,1);app.open(AlertsApp::Alerts);
            Labels longProduct;app.paint(longProduct,b.size,productTheme);
            assert(longProduct.scaleOf("ABCDEFGHIJKLMN")==productTheme.textScale);
            assert(longProduct.scaleOf("NOT RECENT 18h HIGH BLE")==1);
            const auto longLabels=b.drawn();
            assert(longLabels.scaleOf("ABCDEFGHIJKLMN")==app.theme().textScale);
            assert(longLabels.scaleOf("NOT RECENT 18h HIGH BLE")==1);
            // The longest row there is: a client of a plate reader's maker, heard hours ago. It still fits.
            AlertsApp::LiveAlert longest=longEntry;longest.kind="WIFI CLIENT";longest.what="PLATE READER";
            app.live(&longest,1);app.open(AlertsApp::Alerts);
            Labels longestProduct;app.paint(longestProduct,b.size,productTheme);
            assert(longestProduct.scaleOf("NOT RECENT 18h PLATE READER")==1);
            const auto longestLabels=b.drawn();
            assert(longestLabels.shrunk==0 && longestLabels.has("NOT RECENT 18h PLATE READER"));
            // Heard just now it has the level and the radio as well; a shorter word keeps its level when old.
            {auto now=longest;now.lastSeconds=5;now.heardAtMs=65531000;app.live(&now,1);app.open(AlertsApp::Alerts);
             const auto page=b.drawn();assert(page.shrunk==0 && page.has("HIGH CLIENT PLATE READER 5s"));
             auto dash=longest;dash.what="DASH CAM";app.live(&dash,1);app.open(AlertsApp::Alerts);
             const auto old=b.drawn();assert(old.shrunk==0 && old.has("NOT RECENT 18h HIGH DASH CAM"));
             app.live(&longest,1);app.open(AlertsApp::Alerts);}
            app.perform(S::RowBase);
            {bool said=false;const auto& d=app.detailModel();
             for(std::size_t i=0;i<d.count;++i)said|=!std::strcmp(d.fields[i].label,"WHAT") && !std::strcmp(d.fields[i].value,"PLATE READER");
             assert(said);}
            app.open(AlertsApp::Alerts);
            app.huntClock(558000);
            app.live(&a,1);app.perform(S::RowBase);
            app.huntClock(601000);b.beat();assert(b.drawn().has("10m AGO"));
            // New data replaces the historical strength and resets the displayed age.
            a.signal=-85;a.heardAtMs=601000;a.lastSeconds=0;app.live(&a,1);b.beat();
            assert(b.drawn().has("0s AGO") && b.drawn().has("-85 dBm"));
            app.huntClock(602000);b.act(S::Navigate);
            assert(app.listModel().rows[0].signalBars==1 && b.drawn().has("HIGH BLE 1s AGO"));
            assert(app.listModel().rows[0].signalRole==Role::AccentHigh);
            app.huntClock(660999);app.tick(660999);assert(!std::strstr(app.listModel().rows[0].subtitle,"NOT RECENT"));
            app.huntClock(661000);app.tick(662000);assert(b.drawn().has("NOT RECENT 1m HIGH BLE"));
        }
        // A detector refresh can rerank alerts while a finger is down.
        {
            Bench b(navBarContent(size));AlertsApp app(b.input,b.size);app.hosted(true);
            std::array<AlertsApp::LiveAlert,20> alerts{};
            for(std::size_t i=0;i<alerts.size();++i) {
                alerts[i].key=101+i;alerts[i].kind="BLE";alerts[i].signal=-65;
                std::snprintf(alerts[i].why,sizeof alerts[i].why,"MATCH %u",unsigned(i));
            }
            app.history(true);app.live(alerts.data(),alerts.size());
            Runtime runtime(app,b.size,b.strip,480*8);b.use(app,runtime);
            b.dragUp();const int listOffset=app.scrollOffset();assert(listOffset>0);
            const Point p=middle(b.row(1));const auto hit=app.hits(b.size).at(p);
            assert(hit>=S::RowBase && hit+1<S::RowBase+alerts.size());
            const auto slot=hit-S::RowBase;
            const auto original=alerts[slot].key;
            auto g=b.input.generation();runtime.pointer({PointerPhase::Down,p,g});
            std::swap(alerts[slot],alerts[slot+1]);app.live(alerts.data(),alerts.size());
            runtime.pointer({PointerPhase::Up,p,g});b.settle();
            assert(app.page()==AlertsApp::Alert && app.focusKey()==original);
            b.tap(b.alertButton(1));assert(app.page()==AlertsApp::Hunt && app.focusKey()==original);
            b.tap(b.chip());assert(app.page()==AlertsApp::Alert && app.focusKey()==original);
            b.tap(b.chip());assert(app.page()==AlertsApp::Alerts && app.scrollOffset()==listOffset);
            assert(!std::strcmp(app.frameModel().title,"OLD HIGH"));
            assert(app.rested());app.live(alerts.data(),alerts.size());        // It kept its rows under that finger: in its own order again.
            // If the touched match disappears, releasing over its replacement does nothing.
            g=b.input.generation();runtime.pointer({PointerPhase::Down,p,g});
            alerts[slot].key=999;app.live(alerts.data(),alerts.size());
            runtime.pointer({PointerPhase::Up,p,g});b.settle();assert(app.page()==AlertsApp::Alerts);
            g=b.input.generation();runtime.pointer({PointerPhase::Down,p,g});
            b.input.reset();runtime.pointer({PointerPhase::Up,p,g});b.settle();assert(app.page()==AlertsApp::Alerts);
            b.dragUp();assert(app.page()==AlertsApp::Alerts);
            b.tap(b.tab(1));assert(app.page()==AlertsApp::Pick && app.frameModel().navigate==exitAction);
            b.tap(b.row(0));assert(app.page()==AlertsApp::Hunt);b.tap(b.chip());assert(app.page()==AlertsApp::Pick);
        }
        // ---- ALERTS, WATCH and HUNT
        {
            Bench b(size);AlertsApp app(b.input,size);Runtime runtime(app,size,b.strip,480*8);b.use(app,runtime);
            const auto alerts=b.drawn();assert(alerts.has("CAM 02") && alerts.has("HIGH CAMERA 0s AGO") && alerts.has("WATCH") && app.unseen()==mock::alerts.size());
            for(int drag=0;drag<12 && app.scrollOffset()<app.scrollLimit();++drag)b.dragUp();
            assert(app.scrollOffset()==app.scrollLimit());
            const auto bottom=app.list().layout(app.contentSize());
            assert(bottom.first+bottom.visible==app.count());
            b.tap(b.row(bottom.visible-1));assert(app.page()==AlertsApp::Alert && app.selected()==app.count()-1);
            b.act(S::Navigate);b.act(S::RowBase+3);assert(app.page()==AlertsApp::Alert && app.selected()==3);
            const auto drone=b.drawn();assert(drone.has("DRONE 07") && drone.has("DETAILS") && drone.has("ACK"));
            b.tap(b.alertButton(2));assert(app.acknowledged(3) && app.unseen()==mock::alerts.size()-1 && b.drawn().has("UNACK"));
            b.tap(b.alertButton(1));assert(app.page()==AlertsApp::Hunt && app.hunted()==3 && b.drawn().has("DRONE 07"));
            const int level=app.level();b.beat();assert(app.level()!=level);                    // the reading moves
            // WATCH: add a name with the keyboard, digits included; an empty name adds nothing.
            b.tap(b.tab(1));assert(app.page()==AlertsApp::Watch && app.watchCount()==3 && b.drawn().has("VAN 7"));
            b.tap(b.primary());assert(app.page()==AlertsApp::WatchAdd);
            for(const char* k:{"v","a","n","SPACE","8"})b.key(k);
            assert(b.drawn().has("van 8"));b.key("OK");
            assert(app.page()==AlertsApp::Watch && app.watchCount()==4 && !std::strcmp(app.watchName(3),"van 8"));
            b.tap(b.primary());b.key("OK");assert(app.page()==AlertsApp::Watch && app.watchCount()==4);
            // A row asks before removing.
            b.tap(b.row(0));assert(app.page()==AlertsApp::WatchRemove && b.drawn().has("TAG 04"));
            b.tap(b.answer(1));assert(app.page()==AlertsApp::Watch && app.watchCount()==4);
            b.tap(b.row(0));b.tap(b.answer(0));assert(app.watchCount()==3 && !std::strcmp(app.watchName(0),"VAN 7"));
            // ADD goes dead when the list is full.
            while(app.watchCount()<AlertsApp::watchCap){b.tap(b.primary());b.key("x");b.key("OK");}
            assert(app.frameModel().primary.state==Availability::Disabled);b.drawn();
            // From outside: straight to the hunt for one alert.
            app.hunt(1);assert(app.page()==AlertsApp::Hunt && app.hunted()==1);
        }
        {
            using F=FilesApp;
            F::Entry files[F::most]{};size_t n=0;
            for(size_t i=0;i<F::most+2;++i) {
                F::Entry e{};std::snprintf(e.name,sizeof e.name,"lookout_journal_%03u.txt",unsigned(i));
                e.modified=F::cardTime(315532800);F::keepNewest(files,n,e);
            }
            F::keepNewest(files,n,{"lookout_wardrive_002.csv",41280,false,1704067200});
            F::keepNewest(files,n,{"lookout_coverage_001.csv",8192,true,1704067260});
            assert(n==F::most && files[0].modified==1704067260 && files[1].modified==1704067200 && !files[2].modified);
            Bench b(size);F app(b.input,size);Runtime runtime(app,size,b.strip,480*8);b.use(app,runtime);
            app.list(files,n,F::most+4,99,true);
            assert(b.drawn().has("Coverage 001"));b.tap(b.row(1));
            assert(app.page()==F::File && b.drawn().has("2024-01-01 00:00") && b.drawn().has("41280 BYTES"));
            // A closed recording can be sent by itself; it asks first, and names the file.
            assert(b.drawn().has("SEND") && b.drawn().has("DELETE"));
            b.act(F::ButtonB);assert(app.page()==F::SendOne);assert(b.drawn().has("SEND Wardrive 002?"));assert(b.drawn().has("RESTARTS. SCANS PAUSE."));
            b.tap(b.answer(1));assert(app.page()==F::File && !app.wantsUpload());
            b.act(F::ButtonB);b.tap(b.answer(0));assert(app.page()==F::Upload && app.wantsUpload()==1 && !std::strcmp(app.uploadFile(),"lookout_wardrive_002.csv"));
            // A file being written, and a file that is not a recording, have no SEND.
            b.tap(b.tab(0));b.tap(b.row(0));assert(app.page()==F::File && !b.drawn().has("SEND"));b.act(F::ButtonB);assert(app.page()==F::File);
            b.act(F::Navigate);b.tap(b.row(2));assert(app.page()==F::File && !b.drawn().has("SEND"));b.act(F::ButtonB);assert(app.page()==F::File);
            b.act(F::Navigate);b.dragUp();b.act(F::RowBase+n-1);
            assert(b.drawn().has("DATE UNKNOWN"));
            // UPLOAD: what is due for each service, and SEND, which asks. Nothing goes by itself.
            b.act(F::Navigate);b.tap(b.tab(2));assert(app.page()==F::Upload);
            assert(b.drawn().has("READING CARD") && app.wantsUpload()==1);
            F::Uploads u;u.state=F::Uploads::Idle;u.network=true;
            u.service[0]={true,true,3,1,0,false};u.service[1]={true,true,2,2,1,false};u.service[2]={true,false,4,0,0,false};
            app.uploads(u);
            {const auto page=b.drawn();assert(page.has("3 DUE") && page.has("3 DUE, 1 SENT") && page.has("2 DUE, 2 SENT, 1 REFUSED") && page.has("NOT BUILT") && page.has("NOT SENT YET") && page.has("SEND ALL") && page.has("CHANGE"));}
            assert(u.due()==5);                                   // A service with no description counts for nothing.
            assert(u.recordings()==3);                            // The most any one service is owed.
            // A service SEND ALL leaves out says how many it has had, at full size at any count, and is not in what SEND ALL offers.
            {
                const auto before=u.service[2];
                u.service[2]={true,true,500,12,0,false,false};app.uploads(u);
                auto full=[&](const char* value){const auto page=b.drawn();return page.has(value) && page.scaleOf(value)==app.theme().textScale;};
                assert(full("12 SENT") && b.drawn().has("NOT IN SEND ALL, 500 LEFT") && !b.drawn().has("NOT BUILT"));
                assert(u.due()==5 && u.recordings()==3);
                u.service[2]={true,true,0,512,0,false,false};app.uploads(u);assert(full("512 SENT"));
                u.service[2]={true,true,500,11,1,false,false};app.uploads(u);assert(full("11 SENT") && b.drawn().has("NOT IN SEND ALL, 1 REFUSED"));
                u.service[2].stopped=true;app.uploads(u);assert(full("STOPPED"));
                u.service[2].key=false;app.uploads(u);assert(full("NO KEY") && b.drawn().has("TAP TO ADD IT"));
                u.service[2]={true,true,500,12,0,false,false};app.uploads(u);
                // With nothing due elsewhere there is no SEND ALL to press.
                auto only=u;only.service[0].due=only.service[1].due=0;app.uploads(only);
                assert(!b.drawn().has("SEND ALL"));b.act(F::Primary);assert(app.page()==F::Upload);
                u.service[2]=before;app.uploads(u);
            }
            b.act(F::Primary);assert(app.page()==F::Send && b.drawn().has("RESTARTS. SCANS PAUSE.") && b.drawn().has("SEND 3 RECORDINGS?"));
            b.tap(b.answer(1));assert(app.page()==F::Upload && app.wantsUpload()==1);
            b.act(F::Primary);b.tap(b.answer(0));assert(app.page()==F::Upload && app.wantsUpload()==2 && !app.uploadFile()[0]);
            // While a run is on there is no SEND but CANCEL, and the page says where it is.
            assert(!app.wantsCancel());
            u.state=F::Uploads::Sending;u.job=2;u.jobs=5;u.to=1;u.percent=40;app.uploads(u);
            {const auto page=b.drawn();assert(page.has("2 OF 5") && page.has("SENDING") && page.has("40%") && !page.has("CHANGE") && !page.cut && page.has("CANCEL") && !page.has("SEND ALL"));}
            {auto step=u;step.phase=F::Uploads::Packing;app.uploads(step);assert(b.drawn().has("PACKING") && b.drawn().has("40%"));step.phase=F::Uploads::Waiting;app.uploads(step);assert(b.drawn().has("WAITING"));step.service[0].ran=1;app.uploads(step);assert(b.drawn().has("1 SENT") && !b.drawn().has("3 DUE, 1 SENT"));app.uploads(u);}
            // Drives are counted, not sends to each service; the longest of these lines is whole on the page.
            {auto many=u;many.job=many.jobs=512;many.to=2;many.percent=100;app.uploads(many);const auto page=b.drawn();assert(page.has("512 OF 512") && page.has("100%") && !page.cut);app.uploads(u);}
            b.act(F::Primary);assert(app.page()==F::Upload && app.wantsUpload()==2 && app.wantsCancel()==1);
            u.state=F::Uploads::Idle;u.ended=F::Uploads::Done;u.sentNow=4;u.askedNow=5;u.service[0].due=0;u.service[1].due=1;u.service[1].stopped=true;app.uploads(u);
            {const auto page=b.drawn();assert(page.has("4 OF 5 SENT") && page.has("STOPPED") && !page.cut);}
            {auto done=u;done.sentNow=done.askedNow=1;app.uploads(done);assert(b.drawn().has("1 OF 1 SENT"));done.sentNow=done.askedNow=0;app.uploads(done);assert(b.drawn().has("NOTHING TO SEND"));done.sentNow=done.askedNow=512;app.uploads(done);const auto page=b.drawn();assert(page.has("512 OF 512 SENT") && !page.cut);app.uploads(u);}
            // No network name, or nothing due: nothing to press.
            u.network=false;app.uploads(u);b.act(F::Primary);assert(app.page()==F::Upload && b.drawn().has("SET UP"));
            u.network=true;u.service[1].due=0;app.uploads(u);b.act(F::Primary);assert(app.page()==F::Upload);
            u.ended=F::Uploads::NotJoined;app.uploads(u);assert(b.drawn().has("NOT JOINED") && b.drawn().has("CHECK IT"));
            app.keysSaved();assert(!b.drawn().has("NOT JOINED") && !b.drawn().has("CHECK IT"));                   // New details: the old word goes.
            b.tap(b.tab(0));assert(app.page()==F::Files);
            // The card worker filters before retaining a page. Exercise ties at its boundary.
            auto populate=[&] {
                F::Entry batch[F::most]{};std::size_t kept=0,total=0;
                for(int i=0;i<40;++i) {
                    F::Entry e{};std::snprintf(e.name,sizeof e.name,"lookout_wardrive_%03d.csv",i);
                    e.modified=1704067200;if(!app.listing().accepts(e))continue;
                    ++total;F::keepNewest(batch,kept,e);
                }
                app.list(batch,kept,total,1,true);
            };
            b.tap(b.tab(1));assert(app.recordingsOnly());populate();
            assert(b.drawn().has("Wardrive 039"));b.act(F::Older);populate();
            assert(b.drawn().has("Wardrive 023"));b.act(F::Older);populate();
            assert(b.drawn().has("Wardrive 007"));b.act(F::Newest);populate();
            assert(b.drawn().has("Wardrive 039"));
            app.openSaved(-1,12);
            assert(app.listing().accepts({"lookout_track_012.gpx",0,false}));
            assert(!app.listing().accepts({"lookout_wardrive_012.csv",0,false}));
            app.openSaved(2,-1);populate();assert(app.count()==1 && b.drawn().has("Wardrive 002"));
            app.list(nullptr,0,0,0,false,true);
            assert(b.drawn().has("CARD READ FAILED") && b.drawn().has("RETRY"));
            auto beforeRetry=app.wantsList();b.act(F::Primary);
            assert(app.wantsList()==beforeRetry+1 && app.listing().focused());
            // After the restart to send, the board opens here.
            app.openUploads();assert(app.page()==F::Upload);
            app.enableFolders();app.openRecordings();
            assert(!std::strcmp(app.listing().folder,folders::drives));
            const F::Entry dir{"Drive 003",0,false,0,true};
            app.list(&dir,1,1,0,true);assert(app.wantsDrive()==-1);b.tap(b.row(0));
            assert(folders::folderId(app.listing().folder)==1003);
            // A drive opens on what it came to. Nothing is claimed before the card has been read.
            {
                using Facts=F::DriveFacts;
                assert(app.page()==F::Drive && app.wantsDrive()==3 && app.driveAsked()==1);
                {const auto page=b.drawn();assert(page.has("DRIVE 003") && page.has("READING THE CARD") && !page.has("NONE") && !page.has("0"));}
                auto all=[&] {                              // The fields are more than a landscape page holds at once.
                    for(int i=0;i<8 && app.scrollOffset();++i)b.dragUp(true);
                    auto page=b.drawn();assert(!page.cut && !page.shrunk);
                    for(int i=0;i<8 && app.scrollOffset()<app.scrollLimit();++i) {
                        b.dragUp(false,60);const auto rest=b.drawn();assert(!rest.cut && !rest.shrunk);
                        for(int k=0;k<rest.count && page.count<96;++k)std::memcpy(page.seen[page.count++],rest.seen[k],sizeof rest.seen[k]);
                    }
                    return page;
                };
                Facts facts;facts.state=Facts::Reading;facts.percent=40;facts.summary.networks=900;app.driveFacts(facts);
                {const auto page=all();assert(page.has("READING THE DRIVE 40%") && page.has("900") && page.has("-") && !page.has("0") && !page.has("0 ft") && !page.has("NONE") && !page.has("NOT RECORDED"));}
                // Read from the two files: the alerts and the card's trouble are not known, and it says so.
                facts.state=Facts::Ready;auto& sum=facts.summary;
                std::strcpy(sum.started,"2026-12-15 21:57");sum.seconds=316;sum.metres=1380;sum.networks=2218;sum.devices=12805;app.driveFacts(facts);
                {const auto page=all();assert(page.has("2026-12-15") && page.has("21:57 UTC") && page.has("5 MIN 16 S") && page.has("0.86 mi") && page.has("2,218") && page.has("12,805") && page.has("NOT RECORDED") && !page.has("NONE") && page.has("SAVED"));}
                // TIME ZONE: the same moment by the holder's clocks, its day too, and no UTC after it. CENTRAL is id 6, JAPAN 22.
                assert(app.timeZone(6) && !app.timeZone(6));{const auto page=all();assert(page.has("2026-12-15") && page.has("15:57") && !page.has("21:57 UTC"));}
                app.timeZone(22);{const auto page=all();assert(page.has("2026-12-16") && page.has("06:57"));}
                app.timeZone(0);assert(all().has("21:57 UTC"));
                // Its own file: they are known.
                sum.recorded=true;sum.alerts=2;sum.seconds=4830;sum.metres=100;app.driveFacts(facts);
                {const auto page=all();assert(page.has("1 H 20 MIN") && page.has("328 ft") && page.has("NO ERRORS") && page.has("NONE") && !page.has("NOT RECORDED") && page.has("SAVED"));}
                sum.cardErrors=13;app.driveFacts(facts);assert(all().has("13 ERRORS") && b.drawn().has("SAVED, CARD RECOVERED"));
                sum.rowsLost=274;sum.atLeast=true;sum.networks=sum.devices=1234567;app.driveFacts(facts);
                {const auto page=all();assert(page.has("274") && page.has("SAVED WITH GAPS") && page.has("1,234,567 OR MORE"));}
                for(auto state:{Facts::BeingRecorded,Facts::NoFiles,Facts::NoCard,Facts::Failed,Facts::NoMemory}){Facts none;none.state=state;app.driveFacts(none);assert(!b.drawn().cut && !b.drawn().has("SAVED") && !b.drawn().has("NONE"));}
                // TRACK: the way driven, with a mark for each thing on the alert list. Names and addresses made up.
                {
                    static drives::Route way;way.clear();
                    const recon::WatchEntry makers[]={{{0x02,0x00,0x5e},"TEST CAMERA",24,recon::watchAlert},{{0x02,0x00,0x5f},"TEST ROUTER",24,recon::watchWarn}};
                    recon::Watchlist list;list.entries=makers;list.count=2;
                    const uint8_t kinds[]={family::ActionCam,family::Vehicle};
                    static bool routersTold;routersTold=true;
                    app.markWords({&list,kinds,2,[](const void*,uint16_t w){return w!=2 || routersTold;},nullptr});
                    // Figures from its own small file: the way has not been read, so it is asked for, and the figures stay.
                    Facts own;own.state=Facts::Ready;own.summary.recorded=true;own.summary.networks=2218;app.driveFacts(own);
                    auto asked=app.driveAsked();assert(!app.wantsTrack());
                    b.tap(b.detailButton(1));
                    assert(app.page()==F::Track && app.wantsDrive()==3 && app.wantsTrack() && app.driveAsked()==asked+1);
                    {const auto page=b.drawn();assert(page.has("DRIVE 003") && page.has("READING") && page.has("READING THE CARD") && !page.shrunk);}
                    b.act(F::Navigate);assert(app.page()==F::Drive && all().has("2,218"));
                    own.state=Facts::Reading;own.percent=12;app.driveFacts(own);asked=app.driveAsked();
                    assert(all().has("2,218") && b.drawn().has("READING THE DRIVE 12%"));
                    // Being read already: nothing is asked again. The way comes first and its marks after it.
                    b.tap(b.detailButton(1));assert(app.page()==F::Track && app.driveAsked()==asked && b.drawn().has("READING"));
                    for(int i=0;i<200;++i)way.point(10+(i<100?i:100)*5e-5,20+(i<100?0:i-100)*5e-5,false);
                    own.route=&way;app.driveFacts(own);
                    assert(app.trackPage().drawn() && app.trackPage().dotCount()>20 && !app.trackPage().groupCount() && !b.drawn().has("LIST"));
                    const auto heard=[&](uint8_t last,uint8_t maker,const char* name,double north,double east,int dbm,const char* when) {
                        const uint8_t a[6]={2,0,maker,0,0,last};const drives::Heard h{a,false,name,recon::noCompany};
                        const auto which=drives::toldBy(list,h);assert(which);way.heard(h,which,north,east,dbm,when);};
                    heard(1,0x5e,"TEST CAM ONE",10.001,20,-57,"21:57:34");heard(2,0x5e,"",10.00101,20,-80,"21:58:00");heard(3,0x5f,"ROUTER",10.005,20.004,-66,"21:59:10");
                    own.state=Facts::Ready;own.whole=true;app.driveFacts(own);
                    {const auto page=b.drawn();assert(page.has("3 ALERT MATCHES") && page.has("LIST") && page.has("NORTH UP") && page.has("2") && page.has("!") && !page.shrunk);}
                    const auto& drawing=app.trackPage();const auto inside=app.contentSize();
                    assert(drawing.groupCount()==2 && drawing.group(0).count==2 && drawing.group(0).alert && !drawing.group(1).alert);
                    for(std::size_t i=0;i<2;++i){const auto r=drawing.groupRect(i);assert(r.x>=0 && r.y>=TrackPage::room(inside).y && r.x+r.w<=inside.width && r.y+r.h<=inside.height);}
                    // A finger on a mark opens it; the list behind LIST leads to the others.
                    b.tap(b.at(drawing.groupRect(1)));assert(app.page()==F::Mark);
                    {const auto page=all();assert(page.has("3 OF 3") && page.has("TEST ROUTER") && page.has("VEHICLE") && page.has("ROUTER") && page.has("21:59 UTC") && page.has("-66 dBm") && page.has("02:00:5F") && page.has("00:00:03"));}
                    b.tap(b.chip());assert(app.page()==F::Track);
                    b.tap(b.at(drawing.groupRect(0)));assert(b.drawn().has("1 OF 3"));b.tap(b.chip());
                    b.tap(b.primary());assert(app.page()==F::Marks);
                    {const auto page=b.drawn();assert(page.has("MATCHES") && page.has("TEST CAMERA") && page.has("-57 dBm") && page.has("21:57 UTC  WIFI"));}
                    // With the drive's day known, a match has the holder's time; one past midnight is of the next day.
                    std::strcpy(own.summary.started,"2026-03-08 07:30");app.timeZone(6);app.driveFacts(own);   // The night Central goes over to summer time, at 08:00 UTC.
                    assert(b.drawn().has("16:57  WIFI"));
                    own.summary.started[0]=0;app.timeZone(0);app.driveFacts(own);assert(b.drawn().has("21:57 UTC  WIFI"));
                    b.tap(b.row(1));assert(app.page()==F::Mark && b.drawn().has("2 OF 3"));
                    b.tap(b.chip());assert(app.page()==F::Marks);b.tap(b.chip());assert(app.page()==F::Track);
                    // A family switched off has no mark, and a page that was on one goes back to the way.
                    b.tap(b.at(drawing.groupRect(1)));assert(app.page()==F::Mark);
                    routersTold=false;app.driveFacts(own);assert(app.page()==F::Track && app.markCount()==2 && drawing.groupCount()==1 && b.drawn().has("2 ALERT MATCHES"));
                    routersTold=true;
                    // More than there is room for is said; one is said as one; none is said, and has no list.
                    way.more=true;app.driveFacts(own);assert(b.drawn().has("3+ ALERT MATCHES") && !b.drawn().shrunk);
                    way.more=false;way.markCount=1;app.driveFacts(own);assert(b.drawn().has("1 ALERT MATCH"));
                    way.markCount=0;app.driveFacts(own);assert(b.drawn().has("NO ALERT MATCHES") && !b.drawn().has("LIST"));
                    asked=app.driveAsked();b.tap(b.chip());b.tap(b.detailButton(1));assert(app.page()==F::Track && app.driveAsked()==asked);   // Read through already.
                    way.clear();app.driveFacts(own);assert(!drawing.drawn() && b.drawn().has("NO TRACK IN IT"));
                    way.point(10,20,false);app.driveFacts(own);assert(drawing.drawn() && drawing.dotCount()==1 && !b.drawn().cut);          // Stood still.
                    for(int n=-1;n<=1;++n)for(int e=-1;e<=1;++e) {              // The end's flag is whole on the page, wherever the drive ended.
                        way.clear();way.point(0,0,false);way.point(-n*.009,-e*.009,false);way.point(n*.009,e*.009,false);app.driveFacts(own);
                        const auto f=drawing.flag(inside);
                        assert(drawing.drawn() && f.x>=0 && f.y>=TrackPage::room(inside).y && f.x+f.w<=inside.width && f.y+f.h<=inside.height && !b.drawn().cut);
                    }
                    // No memory to read it through: said as that and not as the card's fault, the figures its own file gave stay, and
                    // SEND and TRACK too: TRACK asks again.
                    Facts unread;unread.state=Facts::NoMemory;unread.summary=own.summary;app.driveFacts(unread);
                    {const auto page=b.drawn();assert(page.has("NO MEMORY TO READ IT") && page.has("NOT READ") && !page.has("NO TRACK IN IT") && !page.has("CARD READ FAILED") && !drawing.drawn() && !page.cut && !page.shrunk);}
                    asked=app.driveAsked();b.tap(b.chip());
                    {const auto page=all();assert(app.page()==F::Drive && page.has("2,218") && page.has("NO MEMORY TO READ IT") && page.has("SEND") && page.has("TRACK") && !page.has("SAVED"));}
                    b.tap(b.detailButton(1));assert(app.page()==F::Track && app.wantsTrack() && app.driveAsked()==asked+1 && b.drawn().has("READING THE CARD"));
                    // The card gone while it was read: said here, and there is no way to ask for from the drive's page.
                    Facts none;none.state=Facts::NoCard;app.driveFacts(none);assert(b.drawn().has("NO CARD") && !drawing.drawn());
                    b.tap(b.chip());assert(app.page()==F::Drive && !b.drawn().has("TRACK"));
                }
                // FILES opens the folder; back from there is the drive, read again, and back again the drives.
                const auto listsBefore=app.wantsList();
                b.act(F::Primary);assert(app.page()==F::Files && app.wantsDrive()==-1 && app.wantsList()==listsBefore+1 && folders::folderId(app.listing().folder)==1003);
                const F::Entry own{"Summary.csv",200,false};
                app.list(&own,1,1,0,true);b.tap(b.row(0));assert(app.page()==F::File && b.drawn().has("SUMMARY") && !b.drawn().has("SEND"));
                b.act(F::Navigate);b.act(F::Navigate);assert(app.page()==F::Drive && app.wantsDrive()==3 && app.driveAsked()==4 && !app.wantsTrack() && b.drawn().has("READING THE CARD"));
                b.act(F::Navigate);assert(app.page()==F::Files && !std::strcmp(app.listing().folder,folders::drives));
                // SEND on the drive's own page: it asks, and the recording is that drive's.
                {
                    app.list(&dir,1,1,0,true);b.tap(b.row(0));
                    Facts ready;ready.state=Facts::Ready;ready.summary.networks=2218;app.driveFacts(ready);
                    assert(b.drawn().has("SEND") && b.drawn().has("TRACK") && b.drawn().has("FILES") && !b.drawn().cut);
                    const auto sends=app.wantsUpload();
                    b.act(F::ButtonA);assert(app.page()==F::SendDrive && b.drawn().has("SEND DRIVE 003?") && app.wantsDrive()==3);
                    b.act(F::No);assert(app.page()==F::Drive && app.wantsUpload()==sends);
                    b.act(F::ButtonA);b.act(F::Yes);
                    assert(app.page()==F::Upload && app.wantsUpload()==sends+1 && !std::strcmp(app.uploadFile(),"lookout_wardrive_1003.csv") && !app.uploadDriveCount() && !app.uploadFromDrive());
                    // Nothing to send in it, or a run on: no SEND.
                    F::Uploads idle;idle.state=F::Uploads::Idle;app.uploads(idle);
                    app.openRecordings();app.list(&dir,1,1,0,true);b.tap(b.row(0));
                    Facts empty;empty.state=Facts::Ready;app.driveFacts(empty);assert(!b.drawn().has("SEND"));b.act(F::ButtonA);assert(app.page()==F::Drive);
                    app.driveFacts(ready);F::Uploads on;on.state=F::Uploads::Sending;app.uploads(on);assert(!b.drawn().has("SEND"));b.act(F::ButtonA);assert(app.page()==F::Drive);
                    app.uploads(idle);b.act(F::Navigate);
                }
                // Several drives ticked and sent together.
                {
                    const F::Entry several[]={{"Drive 018",0,false,1796000000,true},{"Drive 012",0,false,1795900000,true},{"Drive 003",0,false,0,true},{"Earlier drives",0,false,0,true}};
                    app.list(several,4,4,0,true);assert(b.drawn().has("SELECT") && !b.drawn().has("SEND") && b.drawn().has("4 DRIVES"));
                    b.act(F::Primary);assert(app.page()==F::Pick && b.drawn().has("TICK DRIVES TO SEND") && b.drawn().has("[ ]") && !b.drawn().has("[X]") && !b.drawn().has("SEND"));
                    b.act(F::Primary);assert(app.page()==F::Pick);                       // Nothing ticked: nothing to send.
                    {const auto page=b.drawn();assert(page.scaleOf("SELECT")==app.theme().textScale && page.scaleOf("TICK DRIVES TO SEND")==app.theme().textScale);}
                    b.tap(b.row(0));b.tap(b.row(1));b.tap(b.row(2));assert(b.drawn().has("SEND") && b.drawn().has("3 TICKED") && b.drawn().has("[X]"));
                    {const auto page=b.drawn();for(const char* label:{"SEND","3 TICKED","[X]"})assert(page.scaleOf(label)==app.theme().textScale);}   // Never small.
                    b.tap(b.row(0));assert(b.drawn().has("2 TICKED"));                     // A second tap takes it off.
                    b.act(F::RowBase+3);assert(b.drawn().has("2 TICKED"));                 // Not a drive.
                    const auto sends=app.wantsUpload();
                    b.act(F::Primary);assert(app.page()==F::SendPicked && b.drawn().has("SEND 2 DRIVES?"));
                    b.act(F::No);assert(app.page()==F::Pick && app.wantsUpload()==sends && !app.uploadDriveCount());
                    b.act(F::Primary);b.act(F::Yes);
                    assert(app.page()==F::Upload && app.wantsUpload()==sends+1 && !app.uploadFile()[0] && app.uploadDriveCount()==2 && app.uploadDrives()[0]==12 && app.uploadDrives()[1]==3);
                    // The 4.3" board's run is told the same: the drives by the numbers their recordings go by.
                    {const auto a=lookout::manager::sending::Asked::of(app);assert(a.tickedCount==2 && a.ticked[0]==1012 && a.ticked[1]==1003 && !a.onlyFile && a.named());}
                    // One ticked is that one recording. SEND ALL after it names none.
                    F::Uploads idle;idle.state=F::Uploads::Idle;app.uploads(idle);
                    app.openRecordings();app.list(several,4,4,0,true);b.act(F::Primary);b.tap(b.row(1));b.act(F::Primary);assert(b.drawn().has("SEND 1 DRIVE?"));b.act(F::Yes);
                    assert(!std::strcmp(app.uploadFile(),"lookout_wardrive_1012.csv") && !app.uploadDriveCount());
                    {const auto a=lookout::manager::sending::Asked::of(app);assert(a.onlyFile==1012+1 && !a.tickedCount);}
                    app.uploads(idle);app.openRecordings();
                }
                // A folder that is not a drive opens as before.
                const F::Entry other{"Drive notes",0,false,0,true};
                app.list(&other,1,1,0,true);b.tap(b.row(0));assert(app.page()==F::Files && app.wantsDrive()==-1);
            }
            // A drive can finish with just one writer. Open the actual saved folder in both cases.
            app.openSaved(-1,1003);
            assert(folders::folderId(app.listing().folder)==1003);
            const F::Entry track{"Track.gpx",100,false};
            app.list(&track,1,1,0,true);b.tap(b.row(0));
            assert(b.drawn().has("Track.gpx") && !b.drawn().has("SEND"));
            const auto uploadsBefore=app.wantsUpload();
            b.act(F::ButtonB);assert(app.page()==F::File && app.wantsUpload()==uploadsBefore);
            app.openSaved(1003,-1);
            assert(folders::folderId(app.listing().folder)==1003);
            const F::Entry csv{"Sightings.csv",100,false};
            app.list(&csv,1,1,0,true);b.tap(b.row(0));b.act(F::ButtonB);
            assert(app.page()==F::SendOne);b.act(F::Yes);
            assert(!std::strcmp(app.uploadFile(),"lookout_wardrive_1003.csv"));
            app.openSaved(1003,1003);b.act(F::Navigate);
            assert(!std::strcmp(app.listing().folder,folders::drives));
            const F::Entry legacy{"Earlier drives",0,false,0,true};
            app.list(&legacy,1,1,0,true);b.tap(b.row(0));
            assert(!app.listing().folder[0] && app.listing().accepts(files[1]));
            b.act(F::Navigate);assert(!std::strcmp(app.listing().folder,folders::drives));
        }
        // ---- FILES > UPLOAD on a board that stays up while it sends (the 4.3" board, src/manager_upload.h)
        {
            using F=FilesApp;using Asked=lookout::manager::sending::Asked;
            Bench b(size);F app(b.input,size);Runtime runtime(app,size,b.strip,480*8);b.use(app,runtime);
            const F::Entry files[]={{"lookout_wardrive_002.csv",41280,false,1704067200}};
            app.list(files,1,1,99,true);
            F::Uploads u;u.state=F::Uploads::Idle;u.network=true;u.stays=true;
            u.service[0]={true,true,3,1,0,false};u.service[1]={true,true,2,2,1,false};u.service[2]={true,true,1,0,0,false};
            app.uploads(u);
            // One recording: the question says what this board gives up, not what a handheld does.
            b.tap(b.row(0));b.act(F::ButtonB);
            {const auto page=b.drawn();assert(app.page()==F::SendOne && page.has("NODE LINK PAUSES.") && !page.has("RESTARTS. SCANS PAUSE.") && !page.cut);}
            b.tap(b.answer(0));assert(app.page()==F::Upload && app.wantsUpload()==1);
            // What was asked, as the board's run is told it: the handheld's own reading of the page.
            {const Asked a=Asked::of(app);assert(a.onlyFile==2+1 && !a.onlyFileBytes && !a.tickedCount && a.named());}
            // While the run is on nothing on the page leads away: its other pages would show a board with no nodes. CANCEL is still the page's.
            u.state=F::Uploads::Sending;u.job=1;u.jobs=1;u.to=1;app.uploads(u);
            b.tap(b.tab(0));assert(app.page()==F::Upload);b.tap(b.tab(1));assert(app.page()==F::Upload);b.act(F::Navigate);assert(app.page()==F::Upload);
            assert(b.drawn().has("CANCEL"));b.act(F::Primary);assert(app.wantsCancel()==1 && app.page()==F::Upload);
            u.state=F::Uploads::Resting;app.uploads(u);
            {const auto page=b.drawn();assert(page.has("BACK WITH NODES") && page.has("CANCEL") && !page.cut);}
            b.tap(b.tab(0));assert(app.page()==F::Upload);
            {auto busy=u;busy.state=F::Uploads::Idle;busy.ended=F::Uploads::RadioBusy;app.uploads(busy);const auto page=b.drawn();assert(page.has("RADIO IS BUSY") && !page.cut);app.uploads(u);}
            u.state=F::Uploads::Finishing;app.uploads(u);
            {const auto page=b.drawn();assert(page.has("LEAVING WI-FI") && !page.has("RESTARTING") && !page.cut);}
            b.tap(b.tab(0));assert(app.page()==F::Upload);
            {auto restarts=u;restarts.stays=false;app.uploads(restarts);assert(b.drawn().has("RESTARTING") && !b.drawn().has("LEAVING WI-FI"));app.uploads(u);}
            // Over, and the network was not joined. New keys forgive that, and the count that follows them brings the old word, still forgiven.
            u.state=F::Uploads::Idle;u.ended=F::Uploads::NotJoined;app.uploads(u);assert(b.drawn().has("NOT JOINED"));
            app.keysSaved();assert(!b.drawn().has("NOT JOINED"));
            app.uploads(u);assert(!b.drawn().has("NOT JOINED"));
            // No restart forgets that the keys were saved, so SEND does: what the next run comes to is news.
            b.act(F::Primary);
            {const auto page=b.drawn();assert(app.page()==F::Send && page.has("NODE LINK PAUSES.") && page.has("SEND 3 RECORDINGS?") && !page.cut);}
            b.tap(b.answer(0));assert(app.wantsUpload()==2 && !Asked::of(app).named());
            app.uploads(u);assert(b.drawn().has("NOT JOINED") && b.drawn().has("CHECK IT"));
            // Once it is over the page is left as ever.
            b.tap(b.tab(0));assert(app.page()==F::Files);
            // A handheld restarts for every run and forgets there: until then the old word stays forgiven, as it did.
            {
                Bench hb(size);F hand(hb.input,size);Runtime hr(hand,size,hb.strip,480*8);hb.use(hand,hr);
                auto h=u;h.stays=false;hand.openUploads();hand.uploads(h);assert(hb.drawn().has("NOT JOINED"));
                hand.keysSaved();hb.act(F::Primary);assert(hb.drawn().has("RESTARTS. SCANS PAUSE."));hb.tap(hb.answer(0));
                hand.uploads(h);assert(!hb.drawn().has("NOT JOINED"));
                // And it is left while it sends, as it was: it has restarted to do nothing else.
                h.state=F::Uploads::Sending;hand.uploads(h);hb.tap(hb.tab(0));assert(hand.page()==F::Files);
            }
        }
        // ---- STATUS, CHECKS and LOGS
        {
            Bench b(size);StatusApp app(b.input,size);Runtime runtime(app,size,b.strip,480*8);b.use(app,runtime);
            app.nodesAlive(9);b.beat();
            const auto status=b.drawn();assert(status.has("BATTERY") && status.has("9 LIVE") && status.has("CHECKS"));
            b.tap(b.tab(1));assert(app.page()==StatusApp::Diagnostics);
            const auto checks=b.drawn();assert(checks.has("PASS") && checks.has("NO FIX") && checks.has("CARD 09:12"));
            b.tap(b.tab(2));assert(app.page()==StatusApp::Logs && app.rowCount()==mock::logs.size() && app.scrollLimit()>0);
            assert(b.drawn().has("SESSION SAVED"));
            StatusApp::Board board{};board.scanning=true;app.open();app.board(board);
            b.tap(b.tab(2));assert(app.page()==StatusApp::Gps && b.drawn().has("NOT HEARD"));
            board.gps=0;board.inView=5;app.board(board);
            assert(b.drawn().has("NO FIX") && b.drawn().has("WAIT FIX"));
            board.gps=1;board.satellites=4;board.latitude=-12.125;board.longitude=123.25;app.board(board);
            assert(b.drawn().has("WAIT DATE") && b.drawn().has("-12.12500") && b.drawn().has("123.25000"));
            board.latitude=8.5;const double farWest=-179.99999;board.longitude=farWest;app.board(board);
            const auto coords=b.drawn();
            assert(coords.scaleOf("8.50000")>0 && coords.scaleOf("-179.99999")==coords.scaleOf("8.50000") && !coords.cut);
            board.gpsDated=true;app.board(board);assert(b.drawn().has("READY"));
            board.gps=0;app.board(board);assert(!b.drawn().has("-179.99999"));
            b.tap(b.tab(0));assert(app.page()==StatusApp::Status);
            assert(app.frameModel().tabCount==3);
            board.nodesOn=true;board.nodes=0;app.board(board);
            assert(b.drawn().has("NO LIVE NODES"));

        }
        std::printf("sections at %dx%d: alerts and status hold; no label cut off\n",size.width,size.height);
    }
}
