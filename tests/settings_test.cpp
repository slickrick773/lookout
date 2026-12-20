#include "settings_storage.h"
// Typed settings rows, and the settings example with its live effects.
#include "settings_app.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace skateboard;
using A=lookout::SettingsApp;
namespace {
Point middle(Rect r){return {r.x+r.w/2,r.y+r.h/2};}
bool inside(Rect inner,Rect outer){return inner.x>=outer.x && inner.y>=outer.y && inner.x+inner.w<=outer.x+outer.w && inner.y+inner.h<=outer.y+outer.h;}
bool apart(Rect a,Rect b){return intersect(a,b).w==0 || intersect(a,b).h==0;}
struct Labels final : Painter {
    int cut=0,count=0;char seen[64][24]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<64)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut off: \"%s\" in %dx%d\n",label,r.w,r.h);}
    }
    bool has(const char* label) const {for(int i=0;i<count && i<64;++i)if(!std::strcmp(seen[i],label))return true;return false;}
};
struct NullDisplay final : Display {bool write(Rect,const uint16_t*) override {return true;}};
}
int main() {
    {
        namespace storage=lookout::settings_storage;
        using App=lookout::SettingsApp::BridgeApp;
        storage::Saved record{3,{}};
        record.values.bridge=true;
        record.values.nodes=true;
        record.values.brightness=65;
        record.values.bridgeApp=App::Biscuit;
        storage::Values decoded;
        assert(storage::decode(&record,storage::previousSize,decoded));
        assert(decoded.bridge && decoded.nodes && decoded.brightness==65);
        assert(decoded.bridgeApp==App::WarDriveGo);
        assert(!storage::decode(&record,sizeof record,decoded));
        record.layout=storage::layout;
        assert(storage::decode(&record,sizeof record,decoded) && decoded.bridgeApp==App::Biscuit);
        assert(!storage::decode(&record,sizeof record-1,decoded));
        {   // A record of the right length with values no row can show: each is put back, the rest are kept,
            // and none of them reaches a list it would be used to pick from.
            storage::Saved bad{storage::layout,{}};
            bad.values.textSize=200;bad.values.idle=9;bad.values.alertMinimum=7;bad.values.brightness=0;bad.values.volume=255;
            bad.values.wifiDwell=99;bad.values.theme=250;bad.values.zone=77;bad.values.autoRec=true;
            std::memset(static_cast<void*>(&bad.values.keyClick),9,1);
            storage::Values back;
            assert(storage::decode(&bad,sizeof bad,back));
            const lookout::SettingsApp::Values fresh{};
            assert(back.textSize==fresh.textSize && back.idle==fresh.idle && back.alertMinimum==fresh.alertMinimum && back.brightness==fresh.brightness);
            assert(back.volume==fresh.volume && back.wifiDwell==fresh.wifiDwell && back.theme==lookout::defaultTheme && back.autoRec && back.keyClick);
            unsigned char seen;std::memcpy(&seen,static_cast<const void*>(&back.keyClick),1);assert(seen==1);
            // Every switch, one at a time, holding each byte that is not a switch: it comes back as a new
            // board has it, and nothing that sends or records is switched on by damage.
            #define LOOKOUT_SWITCHES(X) X(portrait) X(sound) X(cameras) X(trackers) X(droneId) X(vehicles) X(keyClick) \
                X(listenOnly) X(autoRec) X(bridge) X(nodes) X(captureWithRec) X(toys) X(gear)
            for(const int damage:{2,3,0x55,0x80,0xff}) {
                #define X(name) { storage::Saved hurt{storage::layout,{}}; \
                    std::memset(static_cast<void*>(&hurt.values.name),damage,1); \
                    storage::Values got; assert(storage::decode(&hurt,sizeof hurt,got)); \
                    unsigned char byte;std::memcpy(&byte,static_cast<const void*>(&got.name),1); \
                    assert(byte<=1 && got.name==fresh.name); }
                LOOKOUT_SWITCHES(X)
                #undef X
            }
            {   // All of them damaged at once: a new board's switches, so passive, no phone link, no nodes, no recording.
                storage::Saved hurt{storage::layout,{}};
                #define X(name) std::memset(static_cast<void*>(&hurt.values.name),0xff,1);
                LOOKOUT_SWITCHES(X)
                #undef X
                storage::Values got; assert(storage::decode(&hurt,sizeof hurt,got));
                assert(got.listenOnly && !got.bridge && !got.nodes && !got.autoRec && !got.captureWithRec);
            }
            #undef LOOKOUT_SWITCHES
            lookout::SettingsApp::Values same=fresh;assert(!lookout::SettingsApp::repair(same));
        }
        // Layout 4, saved before REC CAPTURE: read as it was, REC CAPTURE at its first value.
        record.layout=4;record.values.captureWithRec=true;
        assert(storage::decode(&record,storage::layout4Size,decoded) && decoded.bridgeApp==App::Biscuit && !decoded.captureWithRec);
        record.layout=storage::layout;
        assert(storage::decode(&record,sizeof record,decoded) && decoded.captureWithRec);
        // Layout 5, saved before the two new families: read as it was, both of them on.
        record.layout=5;record.values.toys=record.values.gear=false;
        assert(storage::decode(&record,storage::layout5Size,decoded) && decoded.captureWithRec && decoded.toys && decoded.gear);   // The choice is kept.
        assert(!storage::decode(&record,sizeof record,decoded));
        record.layout=storage::layout;
        assert(storage::decode(&record,sizeof record,decoded) && !decoded.toys && !decoded.gear);
        // Layout 6, saved before SCAN PACE: read as it was, the scan as it always was.
        record.layout=6;record.values.wifiDwell=lookout::wifidwell::Driving;
        assert(storage::decode(&record,storage::layout6Size,decoded) && !decoded.toys && decoded.wifiDwell==lookout::wifidwell::Driving);
        assert(!storage::decode(&record,sizeof record,decoded));
        record.layout=storage::layout;
        assert(storage::decode(&record,sizeof record,decoded) && decoded.wifiDwell==lookout::wifidwell::Driving);
        assert(!storage::decode(&record,storage::layout6Size,decoded));
        // Layout 7, saved with the old themes and dwell choices: each looked up in the new order.
        record.layout=7;
        {
            namespace d=lookout::wifidwell;
            const uint8_t scans[]={d::Walking,d::Parked,d::Parked,d::Parked,d::Driving};
            for(uint8_t old=0;old<5;++old){record.values.wifiDwell=old;assert(storage::decode(&record,storage::layout9Size,decoded) && decoded.wifiDwell==scans[old]);}
            const auto themed=[&](uint8_t old){record.values.theme=old;assert(storage::decode(&record,storage::layout9Size,decoded));return lookout::themeChoices[decoded.theme].theme;};
            assert(themed(7)==&lookout::nightOwl && themed(8)==&lookout::slime);                  // The two that stay.
            assert(themed(2)==&lookout::daylight && themed(5)==&lookout::subZero && themed(3)==&lookout::nightOwl && themed(200)==&lookout::nightOwl);
            assert(decoded.captureWithRec);
            record.layout=3;record.values.theme=8;                                                // Every older layout too.
            assert(storage::decode(&record,storage::previousSize,decoded) && lookout::themeChoices[decoded.theme].theme==&lookout::slime);
            const uint8_t after8[]={d::Walking,d::Parked,d::Driving};record.layout=8;             // Layout 8: themes as now, paces looked up.
            for(uint8_t old=0;old<3;++old){record.values.wifiDwell=old;record.values.theme=old;assert(storage::decode(&record,storage::layout9Size,decoded) && decoded.wifiDwell==after8[old] && decoded.theme==old);}
            record.layout=storage::layout;record.values.theme=8;record.values.wifiDwell=d::Biking;
            assert(storage::decode(&record,sizeof record,decoded) && decoded.theme==8 && decoded.wifiDwell==d::Biking && decoded.crew==0);
            record.layout=9;record.values.crew=31;assert(storage::decode(&record,storage::layout9Size,decoded) && decoded.theme==8 && decoded.wifiDwell==d::Biking && decoded.crew==0);   // Layout 9, before the crew's themes.
            assert(!storage::decode(&record,sizeof record,decoded));record.values.crew=0;record.layout=storage::layout;           // The new layout is read as it stands.
            // Layout 10, saved before TIME ZONE: read as it was, the zone UTC.
            record.layout=10;record.values.crew=3;record.values.zone=6;
            assert(storage::decode(&record,storage::layout10Size,decoded) && decoded.crew==3 && decoded.zone==0 && !storage::decode(&record,sizeof record,decoded));
            record.layout=11;record.values.crewMore=1;       // Layout 11 ended before the second byte of crew's themes.
            assert(storage::decode(&record,storage::layout11Size,decoded) && decoded.zone==6 && decoded.crewMore==0 && !storage::decode(&record,sizeof record,decoded));
            record.layout=storage::layout;assert(storage::decode(&record,sizeof record,decoded) && decoded.zone==6 && decoded.crewMore==1);record.values.crew=record.values.zone=record.values.crewMore=0;
        }
        // A first start: WALKING, scans that only listen, and no capture beside a recording.
        assert(lookout::SettingsApp::Values{}.wifiDwell==lookout::wifidwell::Driving && !lookout::SettingsApp::Values{}.captureWithRec && lookout::SettingsApp::Values{}.listenOnly);
    }
    {   // Never smaller text: on every tab, every text size, every SCAN PACE and TELL ME choice and
        // each theme, at the board's two shapes as hosted under the bar and alone, scrolled through,
        // each label and value is drawn at the page's text size (hints are the small line by
        // design), whole, and inside its row; a long one takes more lines and its row grows.
        struct Sizes final : Painter {
            int scale=2,small=0,cut=0;const SettingsListModel* model=nullptr;Rect within{};int outside=0;
            void fill(Rect,uint16_t) override {}
            void text(Rect r,const char* label,uint16_t,int used=1) override {
                if(!label || !label[0])return;
                bool hint=false;
                for(std::size_t i=0;model && i<model->count;++i)if(!std::strcmp(model->items[i].hint,label))hint=true;
                if(fitScale(r,label,used)<used || static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut: \"%s\"\n",label);}
                if(!hint && used<scale){++small;std::printf("  small: \"%s\" at %d\n",label,used);}
                if(within.w && (r.x<within.x || r.x+r.w>within.x+within.w))++outside;
            }
        };
        namespace d=lookout::wifidwell;
        int wrapped=0;
        for(Size screen:{Size{480,320},Size{320,480}}) for(bool hosted:{true,false}) for(uint8_t textSize=0;textSize<3;++textSize)
        for(uint8_t choice=0;choice<d::Count;++choice) for(uint8_t theme=0;theme<lookout::themeChoices.size();++theme) {
            Input input;const Size size=hosted?navBarContent(screen):screen;
            A app(input,size);app.hosted(hosted);if(hosted)app.screen(screen);
            A::Values v;v.textSize=textSize;v.wifiDwell=choice;v.alertMinimum=choice%3;v.theme=theme;v.portrait=screen.height>screen.width;app.load(v);
            for(uint32_t page=A::Display;page<A::pages;++page) {
                app.open(static_cast<A::Page>(page));
                const SettingsListModel& m=app.listModel();
                for(int offset=0;;offset+=20) {
                    SettingsListModel at=m;at.scrollOffset=offset;const SettingsListScreen page(at);const Size c=app.contentSize();
                    Sizes p;p.scale=app.theme().textScale;p.model=&m;
                    const auto l=page.layout(c);p.within={l.viewport.x,0,l.viewport.w,c.height};
                    page.paint(p,c,app.theme());
                    assert(p.small==0 && p.cut==0 && p.outside==0);
                    for(std::size_t slot=0;slot<l.visible;++slot) {
                        const auto r=page.rowLayout(c,slot);
                        assert(r.row.h<=l.viewport.h);                                  // A grown row still fits the page.
                        assert(r.value.y>=r.row.y && r.value.y+r.value.h<=r.row.y+r.row.h);
                        if(r.label.h)assert(r.label.y>=r.row.y && r.label.y+r.label.h<=r.row.y+r.row.h);
                        if(r.hint.h)assert(r.hint.y+r.hint.h<=r.row.y+r.row.h);
                    }
                    if(offset>=page.scrollLimit(c))break;
                }
                for(std::size_t i=0;i<m.count;++i){const SettingsListScreen page(m);if(page.valueLines(app.contentSize(),i,app.theme().textScale)>1)++wrapped;}
            }
        }
        assert(wrapped>0);
        {   // The SCAN PACE row on the landscape board: every choice on one line at the page's size.
            Input input;A app(input,navBarContent({480,320}));app.hosted(true);app.screen({480,320});
            for(uint8_t choice=0;choice<d::Count;++choice) {
                A::Values v;v.wifiDwell=choice;app.load(v);app.open(A::Scanning);
                const SettingsListScreen page(app.listModel());
                assert(page.valueLines(app.contentSize(),1,app.theme().textScale)==1 && app.theme().textScale==2);
                assert(!std::strcmp(app.listModel().items[1].hint,d::hints[choice]));
                v.nodes=true;app.load(v);assert(!std::strcmp(app.listModel().items[1].hint,"NODES DO THE SCANNING"));
            }
        }
        std::puts("settings: no text below the page's size, long values wrap, nothing cut off");
    }
    {   // Each choice, as the scan is given it.
        namespace d=lookout::wifidwell;
        static_assert(d::scanFor(d::Walking).mostMs==0 && d::scanFor(d::Walking).budgetMs==0 && d::scanFor(d::Walking).parts==1);
        static_assert(d::scanFor(d::Parked).mostMs==1000 && d::scanFor(d::Parked).budgetMs==13000 && d::scanFor(d::Parked).parts==1);
        static_assert(d::scanFor(d::Biking).mostMs==500 && d::scanFor(d::Biking).budgetMs==7500 && d::scanFor(d::Biking).parts==2);
        static_assert(d::scanFor(d::Driving).mostMs==500 && d::scanFor(d::Driving).budgetMs==5000 && d::scanFor(d::Driving).parts==3);
        static_assert(d::scanFor(d::Count).mostMs==1000);   // Out of range wraps, as the page does.
        assert(!std::strcmp(d::word(d::Walking),"normal") && !std::strcmp(d::word(d::Parked),"busy_longer") && !std::strcmp(d::word(d::Biking),"biking") && !std::strcmp(d::word(d::Driving),"driving"));
    }

    {   // TIME ZONE. The moments are known ones: each side of a change, and where the date differs.
        namespace tz=lookout::clocks;
        const auto is=[](uint8_t id,const char* utc,const char* want) {
            tz::Civil c{};assert(tz::parse(utc,c));const auto l=tz::local(id,tz::seconds(c));char got[40];
            std::snprintf(got,sizeof got,"%04d-%02d-%02d %02d:%02d",l.year,l.month,l.day,l.hour,l.minute);
            if(std::strcmp(got,want)){std::printf("  zone %u: %s is %s, not %s\n",id,utc,got,want);return false;}
            return true;
        };
        assert(is(0,"2026-12-15 21:57","2026-12-15 21:57") && is(6,"2026-12-15 21:23","2026-12-15 15:23") && is(6,"2026-07-04 02:00","2026-07-03 21:00"));
        assert(is(6,"2026-03-08 07:59","2026-03-08 01:59") && is(6,"2026-03-08 08:00","2026-03-08 03:00"));
        assert(is(6,"2026-11-01 06:59","2026-11-01 01:59") && is(6,"2026-11-01 07:00","2026-11-01 01:00"));
        assert(is(8,"2027-03-14 06:59","2027-03-14 01:59") && is(8,"2027-03-14 07:00","2027-03-14 03:00") && is(4,"2026-07-01 12:00","2026-07-01 05:00"));
        assert(is(13,"2026-03-29 00:59","2026-03-29 00:59") && is(13,"2026-03-29 01:00","2026-03-29 02:00") && is(14,"2026-10-25 00:59","2026-10-25 02:59") && is(14,"2026-10-25 01:00","2026-10-25 02:00"));
        assert(is(19,"2026-12-31 18:30","2027-01-01 00:00") && is(11,"2026-01-01 00:00","2025-12-31 20:30"));
        assert(is(25,"2026-04-04 15:59","2026-04-05 02:59") && is(25,"2026-04-04 16:00","2026-04-05 02:00") && is(25,"2026-10-03 15:59","2026-10-04 01:59") && is(25,"2026-10-03 16:00","2026-10-04 03:00"));
        assert(is(26,"2026-09-26 13:59","2026-09-27 01:59") && is(26,"2026-09-26 14:00","2026-09-27 03:00") && is(26,"2027-01-01 00:00","2027-01-01 13:00") && is(200,"2028-02-29 12:00","2028-02-29 12:00"));
        tz::Civil c{};assert(!tz::parse("",c) && !tz::parse("2026-13-01 00:00",c) && !tz::parse("2026-12-15",c));
        for(int64_t day=0;day<40000;++day){const auto back=tz::civil(day*86400+3661);assert(tz::seconds(back)==day*86400+3660);}
        for(std::size_t i=0;i<tz::count;++i)for(std::size_t j=0;j<i;++j)assert(tz::zones[i].id!=tz::zones[j].id && std::strcmp(tz::zones[i].label,tz::zones[j].label));
        // Its page: one list that scrolls, every name whole, the one in use in view when it opens; a tap picks it and goes back.
        for(Size board:{Size{480,320},Size{320,480}}) {
            Input input;A app(input,navBarContent(board));app.hosted(true);app.screen(board);A::Values v;v.portrait=board.height>board.width;app.load(v);
            app.open(A::Display);const auto& row=app.listModel().items[5];
            assert(!std::strcmp(row.label,"TIME ZONE") && !std::strcmp(row.value,"UTC") && row.action==A::PageBase+A::Zones);
            const auto shown=[&](const char* label){Labels l;app.paint(l,app.size(),app.theme());assert(l.cut==0);return l.has(label);};
            for(std::size_t i=0;i<tz::count;++i) {
                app.perform(A::PageBase+A::Zones);assert(app.page()==A::Zones && app.frameModel().back && shown("IN USE") && shown(tz::zone(app.zone()).label));
                const auto revision=app.revision();app.perform(A::ZoneBase+static_cast<Action>(i));
                assert(app.page()==A::Display && app.zone()==tz::zones[i].id && app.revision()==revision+1 && !std::strcmp(app.listModel().items[5].value,tz::zones[i].label));
                assert(shown("DIM AFTER") || board.width>board.height);
            }
            app.perform(A::PageBase+A::Zones);const auto box=app.scrollViewport();assert(box.h>0 && app.scrollLimit()>0);
            bool seen[tz::count]={};
            for(int guard=0;guard<80;++guard) {
                const auto hits=app.hits(app.size());
                for(int y=box.y+2;y<box.y+box.h;y+=6){const auto a=hits.at({box.x+box.w/2,y});if(a>=A::ZoneBase && a<A::ZoneBase+tz::count)seen[a-A::ZoneBase]=true;}
                Labels l;app.paint(l,app.size(),app.theme());assert(l.cut==0);
                if(!app.scrollOffset())break;
                const auto g=input.generation();const Point from{box.x+box.w/2,box.y+20},to{box.x+box.w/2,box.y+100};
                app.dispatch({PointerPhase::Down,from,g},true);app.perform(app.dispatch({PointerPhase::Move,to,g},true));
                const auto end=app.dispatch({PointerPhase::Up,to,g},true);if(end)app.perform(end);
            }
            assert(!app.scrollOffset() && seen[0] && seen[tz::count-1]);
            app.perform(A::Navigate);assert(app.page()==A::Display);app.perform(A::Navigate);assert(app.page()==A::Top);
        }
        std::puts("settings: time zones, their changes of clock, and the list they are picked from");
    }

    // The page on its own: every kind of row, its parts and its taps.
    for(Size size:{Size{480,320},Size{320,480},Size{320,240}}) {
        static const SettingItem items[]={
            {1,"SWITCH",SettingKind::Toggle,"",10,true},{2,"PICK",SettingKind::Choice,"ONE",12},
            {3,"LEVEL",SettingKind::Step,"50%",14},{4,"DO",SettingKind::Command,"GO",16},
            {5,"READ",SettingKind::Info,"42"},{6,"LOCKED",SettingKind::Toggle,"",18,false,Availability::Disabled}};
        const SettingsListModel model{"T",items,6,0};assert(validateSettingsList(model));
        const SettingsListScreen page(model);const auto l=page.layout(size);const auto hits=page.hits(size);
        assert(l.visible>=4 && page.item(size,0)==&items[0] && page.item(size,99)==nullptr);
        for(std::size_t slot=0;slot<l.visible;++slot) {
            const auto r=page.rowLayout(size,slot);const auto& item=*page.item(size,slot);
            assert(inside(r.label,r.row) && inside(r.control,r.row) && apart(r.label,r.control) && inside(r.value,r.control));
            if(!inside(r.row,l.viewport))continue; // a row cut by the bottom edge
            if(item.kind==SettingKind::Step) {
                assert(inside(r.minus,r.control) && inside(r.plus,r.control) && apart(r.minus,r.value) && apart(r.value,r.plus));
                assert(hits.at(middle(r.minus))==item.action && hits.at(middle(r.plus))==item.action+1);
                assert(hits.at(middle(r.label))==0 && hits.at(middle(r.value))==0); // only the buttons act
            } else if(item.kind==SettingKind::Info) assert(hits.at(middle(r.row))==0);
            else if(item.state!=Availability::Available) assert(hits.at(middle(r.row))==0);
            else assert(hits.at(middle(r.label))==item.action && hits.at(middle(r.value))==item.action);
        }
        Labels drawn;page.paint(drawn,size,sized(lookout::nightOwl,size));
        assert(drawn.cut==0 && drawn.has("SWITCH") && drawn.has("ON") && drawn.has("ONE") && drawn.has("50%") && drawn.has("-") && drawn.has("+"));
        if(inside(page.rowLayout(size,3).row,l.viewport))assert(drawn.has("GO")); // the fourth row, where it is wholly on screen
    }
    {   // Validation.
        SettingItem bad[]={{1,"A",SettingKind::Toggle,"",0}};SettingsListModel m{"T",bad,1,0};
        assert(!validateSettingsList(m));                       // a tappable row needs an action
        bad[0].action=5;assert(validateSettingsList(m));
        SettingItem twice[]={{1,"A",SettingKind::Info,"x"},{1,"B",SettingKind::Info,"y"}};
        assert(!validateSettingsList({"T",twice,2,0}));        // ids must differ
        assert(validateSettingsList({"T",nullptr,0,0}));
    }

    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;A app(input,size);assert(app.valid() && app.page()==A::Top);
        uint16_t strip[480*8];NullDisplay display;Runtime runtime(app,size,strip,480*8);uint32_t now=0;
        auto settle=[&](){for(int i=0;runtime.busy();++i){assert(i<400);runtime.step(now++,display);}};
        auto tapAt=[&](Rect r){r.x+=app.origin().x;r.y+=app.origin().y;const auto g=input.generation();
            runtime.pointer({PointerPhase::Down,middle(r),g});runtime.pointer({PointerPhase::Up,middle(r),g});};
        auto row=[&](std::size_t slot){return app.list().rowLayout(app.contentSize(),slot);};
        assert(runtime.start());settle();

        // The list: a row for each page, with how it stands now; each opens its page and back leads to the list.
        {
            const auto& m=app.topModel();assert(m.count==8);
            static constexpr const char* names[]={"SCREEN","SOUND","ALERTS","SCANNING","RECORDING","UPLOAD","NODES + PHONE","ABOUT"};
            for(std::size_t i=0;i<8;++i)assert(!std::strcmp(m.rows[i].label,names[i]));
            assert(m.rows[5].action==A::OpenUploads && !m.rows[5].value[0]);          // Nothing said of uploads until a count was made.
            Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("80%") && l.has("60%") && l.has("MED + HIGH") && l.has("PASSIVE") && l.has("BY HAND"));
            app.uploadState("3 DUE",Role::Warning);assert(!std::strcmp(app.topModel().rows[5].value,"3 DUE"));app.uploadState("",Role::Text);
            static constexpr A::Page pages[]={A::Display,A::Sound,A::Alerts,A::Scanning,A::Recording,A::Nodes,A::About};
            for(const auto page:pages) {
                bool listed=false;for(std::size_t i=0;i<8;++i)listed|=app.topModel().rows[i].action==A::PageBase+page;
                assert(listed);
                app.perform(A::PageBase+page);assert(app.page()==page && app.frameModel().back);
                Labels p;app.paint(p,size,app.theme());assert(p.cut==0 && p.count>1);
                app.perform(A::Navigate);assert(app.page()==A::Top);
            }
            settle();
            tapAt(app.top().rowControl(app.contentSize(),0).rect);settle();assert(app.page()==A::Display);
        }

        // THEME takes effect at once: the palette the page is painted with changes.
        const auto before=app.theme().accent;
        assert(app.values().theme==lookout::defaultTheme && lookout::themeChoices[lookout::defaultTheme].theme==&lookout::nightOwl);   // a new board starts in Night owl
        const uint8_t stepped=static_cast<uint8_t>((lookout::defaultTheme+1)%lookout::themeChoices.size());
        tapAt(row(0).row);assert(app.values().theme==stepped && app.theme().accent!=before);
        assert(runtime.inputReady());settle(); // same rows, so input stayed live
        // Every theme passes the contrast gates, has a name of its own, and draws a switch's knob apart
        // from its track. HIGH and MED look different in all but Slime, which is one colour by choice.
        for(std::size_t i=0;i<lookout::themeChoices.size();++i) {
            const auto& e=lookout::themeChoices[i];const char* const label=lookout::themeLabel(i);
            assert(validateTheme(*e.theme));
            for(const char* c=label;*c;++c)assert(*c<'a' || *c>'z');                            // Capitals, like every other word.
            for(Size board:{Size{480,320},Size{320,480}}) {                                       // No name broken inside a word.
                Input one;A shown(one,navBarContent(board));shown.hosted(true);shown.screen(board);
                A::Values v;v.theme=static_cast<uint8_t>(i);v.crew=v.crewMore=0xff;v.portrait=board.height>board.width;shown.load(v);shown.open(A::Display);
                const SettingsListScreen page(shown.listModel());
                assert(page.valueLines(shown.contentSize(),0,shown.theme().textScale)<=(std::strchr(label,' ')?2:1));
            }
            assert(e.theme->danger!=e.theme->warning || e.theme==&lookout::slime);
            for(std::size_t j=0;j<i;++j)assert(std::strcmp(label,lookout::themeLabel(j)) && std::strcmp(e.id,lookout::themeChoices[j].id));
            struct Square : Painter {       // The last square filled, the knob, and the fill before it, the track.
                uint16_t knob=0,track=0,last=0;bool found=false;Rect at{},box{},in{};
                void fill(Rect r,uint16_t c) override {if(r.w==r.h && r.w>=8){knob=c;track=last;in=box;at=r;found=true;}else if(r.w>r.h && r.h>=14){last=c;box=r;}}
                void text(Rect,const char*,uint16_t,int=1) override {}
            } seen;
            SettingItem one{};one.label="X";one.kind=SettingKind::Toggle;one.action=1;one.on=true;
            const SettingsListModel m{"",&one,1,0,2};const SettingsListScreen page(m);
            page.paint(seen,{320,200},sized(*e.theme,{320,480}));
            assert(seen.found && seen.track==e.theme->accent && seen.knob!=seen.track);
            // A dark knob at full size reads as the switch turned off: the track must show all round it.
            if(e.theme->bright==e.theme->accent)assert(seen.in.x+seen.in.w-(seen.at.x+seen.at.w)>=5 && seen.at.y-seen.in.y>=5);
        }
        // BRIGHTNESS steps by ten, stops at both ends, and can be tapped again without waiting.
        assert(app.brightness()==80);
        tapAt(row(1).plus);tapAt(row(1).plus);assert(app.brightness()==100);
        tapAt(row(1).plus);assert(app.brightness()==100);
        for(int i=0;i<12;++i)tapAt(row(1).minus);
        assert(app.brightness()==10);settle();
        Labels dim;app.paint(dim,size,app.theme());assert(dim.has("10%"));
        // TEXT SIZE overrides the automatic size; AUTO puts it back.
        const int automatic=app.theme().textScale;
        tapAt(row(3).row);assert(app.theme().textScale==1);
        tapAt(row(3).row);assert(app.theme().textScale==2);
        tapAt(row(3).row);assert(app.theme().textScale==automatic);settle();
        // ROTATION asks for the other way up; the firmware then resizes the run loop.
        const bool was=app.portrait();
        tapAt(row(2).row);assert(app.portrait()!=was);
        const Size turned{size.height,size.width};
        assert(runtime.resize(turned));settle();
        assert(app.size().width==turned.width && app.values().theme==stepped && app.brightness()==10); // nothing else changed
        Labels rotated;app.paint(rotated,turned,app.theme());assert(rotated.cut==0 && rotated.has(turned.width<turned.height?"PORTRAIT":"LANDSCAPE"));
        assert(runtime.resize(size));settle();app.perform(A::actionFor(2));settle();assert(app.portrait()==was);

        // ALERTS: a toggle flips and says so.
        app.perform(A::Navigate);app.perform(A::PageBase+A::Alerts);settle();
        assert(app.listModel().count==7 && !std::strcmp(app.listModel().items[4].label,"VEHICLES") && app.values().vehicles && app.listModel().items[4].on);
        {const uint32_t before=app.revision();app.perform(A::actionFor(4));settle();assert(!app.values().vehicles && !app.listModel().items[4].on && app.revision()==before+1);}
        assert(!std::strcmp(app.listModel().items[5].label,"ADULT TOYS") && !std::strcmp(app.listModel().items[6].label,"RADIOS + TOOLS"));
        app.perform(A::actionFor(5));settle();assert(!app.values().toys && app.values().gear && !app.listModel().items[5].on);
        app.perform(A::actionFor(6));settle();assert(!app.values().gear && !app.listModel().items[6].on);
        app.perform(A::actionFor(4));settle();
        // A long page scrolls by dragging where it does not fit.
        if(app.scrollLimit()>0) {
            const auto v=app.scrollViewport();const Point from{v.x+v.w/2,v.y+v.h-4};const auto g=input.generation();
            runtime.pointer({PointerPhase::Down,from,g});runtime.pointer({PointerPhase::Move,{from.x,from.y-300},g});
            runtime.pointer({PointerPhase::Up,{from.x,from.y-300},g});settle();
            assert(app.scrollOffset()==app.scrollLimit());
        }
        // SOUND: VOLUME steps by ten between silent and full and says MUTE at nothing; KEY CLICK and the beep are switches.
        app.perform(A::Navigate);app.perform(A::PageBase+A::Sound);settle();
        {Labels l;app.paint(l,size,app.theme());assert(l.has("VOLUME") && l.has("60%") && l.has("KEY CLICK") && l.has("ALERT BEEP") && app.volume()==60 && app.keyClick());}
        app.perform(A::actionFor(0)+1);settle();assert(app.volume()==70);
        for(int i=0;i<12;++i)app.perform(A::actionFor(0));settle();
        {Labels muted;app.paint(muted,size,app.theme());assert(app.volume()==0 && muted.has("MUTE") && muted.cut==0);}
        for(int i=0;i<12;++i)app.perform(A::actionFor(0)+1);settle();assert(app.volume()==100);
        app.perform(A::actionFor(1));settle();assert(!app.keyClick() && !app.listModel().items[1].on);
        assert(app.values().sound);app.perform(A::actionFor(2));settle();assert(!app.values().sound && !app.listModel().items[2].on);
        // RECORDING.
        app.perform(A::Navigate);app.perform(A::PageBase+A::Recording);
        app.perform(A::actionFor(0));settle();assert(app.autoRec());
        assert(!std::strcmp(app.listModel().items[1].label,"REC CAPTURE") && !app.captureWithRec());
        app.perform(A::actionFor(1));settle();assert(app.captureWithRec() && app.listModel().items[1].on);
        // SCANNING. Both scans only listen until asked. SCAN PACE: DRIVING first; each tap the next choice, round again; every value fits.
        app.perform(A::Navigate);app.perform(A::PageBase+A::Scanning);
        assert(app.listenOnly());app.perform(A::actionFor(0));settle();assert(!app.listenOnly() && !app.listModel().items[0].on);
        assert(!std::strcmp(app.listModel().items[1].label,"SCAN PACE") && !std::strcmp(app.listModel().items[1].value,"DRIVING") && app.wifiDwell()==lookout::wifidwell::Driving);
        for(uint8_t c=lookout::wifidwell::Driving+1;c<=lookout::wifidwell::Driving+lookout::wifidwell::Count;++c) {
            const uint32_t before=app.revision();
            app.perform(A::actionFor(1));settle();
            Labels d;app.paint(d,size,app.theme());
            assert(app.wifiDwell()==c%lookout::wifidwell::Count && app.revision()==before+1 && d.cut==0 &&
                   !std::strcmp(app.listModel().items[1].value,lookout::wifidwell::label(c)));
        }
        for(int tap=0;tap<3;++tap){app.perform(A::actionFor(1));settle();}        // On from DRIVING: PARKED, WALKING, BIKING.
        assert(app.wifiDwell()==lookout::wifidwell::Biking);
        // NODES + PHONE: two pages of the host's.
        app.perform(A::Navigate);app.perform(A::PageBase+A::Nodes);
        assert(app.listModel().count==2 && app.listModel().items[0].action==A::OpenConnections && app.listModel().items[1].action==A::OpenNodeUpdate);
        app.setBridge(true);assert(!std::strcmp(app.topModel().rows[6].value,"PHONE"));app.setNodes(true);assert(app.bridge() && app.nodes() && !std::strcmp(app.topModel().rows[6].value,"BOTH"));
        // The list says what was chosen.
        app.perform(A::Navigate);
        assert(!std::strcmp(app.topModel().rows[1].value,"100%") && !std::strcmp(app.topModel().rows[3].value,"ACTIVE") && !std::strcmp(app.topModel().rows[4].value,"AUTO"));
        // ABOUT: RESTORE asks first; CANCEL keeps everything, RESTORE resets all but the way up.
        {   // ABOUT shows the board's own address once it is known (a made-up one here), and RESTORE is still the row under it.
            uint8_t own[6];for(uint8_t i=0;i<6;++i)own[i]=static_cast<uint8_t>(2+i);
            Input other;A about(other,size);about.perform(A::PageBase+A::About);
            uint8_t ble[6];for(uint8_t i=0;i<6;++i)ble[i]=static_cast<uint8_t>(0x1A+i);
            about.deviceAddress(own,ble);Labels l;about.paint(l,size,about.theme());
            char shown[18];std::snprintf(shown,sizeof shown,"%02X:%02X:%02X:%02X:%02X:%02X",own[0],own[1],own[2],own[3],own[4],own[5]);
            assert(l.cut==0 && l.has("WIFI") && l.has(shown) && about.listModel().count==6);
            assert(!std::strcmp(about.listModel().items[4].value,"NOT SENT"));about.setBridge(true);assert(!std::strcmp(about.listModel().items[4].value,"Lookout-1D1E1F"));
            about.perform(A::actionFor(2));assert(!about.asking());about.perform(A::actionFor(5));assert(about.asking());
        }
        app.perform(A::PageBase+A::About);settle();
        // Nothing made up is on it, and the version is what the product says it is.
        assert(app.listModel().count==2 && !std::strcmp(app.listModel().items[0].label,"VERSION") && !std::strcmp(app.listModel().items[0].value,"DEV"));
        app.version("TEST 7");{Labels v;app.paint(v,size,app.theme());assert(!std::strcmp(app.listModel().items[0].value,"TEST 7") && v.cut==0);}
        app.perform(A::actionFor(1));settle();assert(app.asking());
        {Labels q;app.paint(q,size,app.theme());assert(q.cut==0 && q.has("RESTORE DEFAULTS?") && q.has("NODES + PHONE GO OFF"));}
        app.perform(A::Cancel);settle();assert(!app.asking() && app.page()==A::About && app.values().theme==stepped && !app.listenOnly() && app.volume()==100 && app.wifiDwell()==lookout::wifidwell::Biking);
        app.perform(A::actionFor(1));app.perform(A::Accept);settle();
        assert(app.wifiDwell()==lookout::wifidwell::Driving && !app.captureWithRec());
        assert(!app.asking() && app.values().theme==lookout::defaultTheme && app.brightness()==80 && app.listenOnly() && !app.autoRec() && !app.bridge() && !app.nodes() && app.values().vehicles && app.portrait()==was);
        assert(app.volume()==60 && app.keyClick() && app.values().sound);
        {   // Saved values go back in, and a theme number from another build is brought into range.
            A::Values saved=app.values();saved.volume=30;saved.listenOnly=false;saved.theme=200;saved.portrait=app.portrait();
            app.load(saved);assert(app.volume()==30 && !app.listenOnly() && app.values().theme<lookout::themeChoices.size());
            saved.wifiDwell=7;app.load(saved);assert(app.wifiDwell()==7%lookout::wifidwell::Count);
            app.load(A::Values{app.values().theme,80,0,2,app.portrait()});
        }
        std::printf("settings at %dx%d: rows, live theme / brightness / text size / rotation, the list, its pages and restore hold; no label cut off\n",size.width,size.height);
    }
}
