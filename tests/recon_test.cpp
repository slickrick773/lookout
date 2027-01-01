// The Wi-Fi and BLE recon pages: layouts, mock data binding, sorting, filters, scrolling and the radio stubs.
#include "mock_feed.h"
#include "recon_app.h"
#include "skateboard/core/device_kinds.h"
#include "skateboard/navbar.h"
#include <string>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace skateboard;
using A=lookout::ReconApp;
namespace recon=lookout::recon;
namespace {
Point middle(Rect r){return {r.x+r.w/2,r.y+r.h/2};}
struct Labels final : Painter {
    int cut=0,count=0;char seen[96][48]{};int scales[96]{};Rect boxes[96]{};
    int strongBars=0,mediumBars=0;
    void fill(Rect r,uint16_t ink) override {
        if(r.w!=5 || r.h<3)return;
        if(ink==slick.success)++strongBars;
        if(ink==slick.warning)++mediumBars;
    }
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<96){std::snprintf(seen[count],sizeof seen[count],"%s",label);scales[count]=scale;boxes[count]=r;}
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut off: \"%s\" in %dx%d\n",label,r.w,r.h);}
    }
    int scaleOf(const char* label) const {for(int i=0;i<count && i<96;++i)if(!std::strcmp(seen[i],label))return scales[i];return 0;}
    int lastScale(const char* label) const {
        for(int i=std::min(count,96)-1;i>=0;--i)if(!std::strcmp(seen[i],label))return scales[i];
        return 0;
    }
    Rect lastBox(const char* label) const {
        for(int i=std::min(count,96)-1;i>=0;--i)if(!std::strcmp(seen[i],label))return boxes[i];
        return {};
    }
    bool has(const char* label) const {for(int i=0;i<count && i<96;++i)if(!std::strcmp(seen[i],label))return true;return false;}
};
struct NullDisplay final : Display {bool write(Rect,const uint16_t*) override {return true;}};
// Find the on-screen rect of a keyboard key by label, offset into screen space.
static Rect reconKey(lookout::ReconApp& app,const char* label) {
    for(std::size_t i=0;;++i){const auto c=app.reconKeyControl(i);if(!c.action)return {};
        if(c.label && !std::strcmp(c.label,label))return c.rect;}
}

// The stubs do nothing; these only count what the pages ask for.
struct CountingWifi final : lookout::hal_wifi::Radio {
    int scanOn=0,scanOff=0,surveyOn=0,surveyOff=0,captureOn=0,captureOff=0,bandCalls=0;
    void scan(bool on) override {(on?scanOn:scanOff)++;}
    void bands(lookout::hal_wifi::Bands) override {++bandCalls;}
    void survey(bool on) override {(on?surveyOn:surveyOff)++;}
    void capture(bool on,uint8_t) override {(on?captureOn:captureOff)++;}
};
struct CountingBle final : lookout::hal_ble::Radio {
    int scanOn=0,scanOff=0,minimumCalls=0;int8_t minimum=0;
    void scan(bool on) override {(on?scanOn:scanOff)++;}
    void minimumSignal(int8_t dbm) override {++minimumCalls;minimum=dbm;}
};
}
int main() {
    for(Size full:{Size{480,320},Size{320,480}}) {
        const Size size=navBarContent(full);
        Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);
        core::NetworkTracker networks;
        core::ProbeTracker probes;
        const core::NetworkTracker::Sighting aps[]={
            {{2,0,0,0,0,1},"BENCH AP",6,20,0,-54},
            {{2,0,0,0,0,2},"ABCDEFGHIJ0123456789KLMNOPQRSTUV",36,20,0,-62}};
        const core::ProbeTracker::Sighting queries[]={
            {{2,0,0,0,0,3},"",true,core::noCompany,-54},
            {{2,0,0,0,0,4},"BENCH AP",false,core::noCompany,-61}};
        assert(networks.pass(aps,2,1000) && probes.pass(queries,2,1000));
        A app(input,size,wifi,ble,recorder,networks.store(),nullptr,nullptr,nullptr,&probes.store());
        app.hosted(true);app.measuredHistory(true);
        {   // Delayed SD reply reaches a public BLE detail, never a random address.
            core::DeviceTracker radios;
            core::DeviceTracker::Sighting samples[]={
                {{4,0,0,0,0,1},"TEST PUBLIC",false,core::noCompany,-42},
                {{4,0,0,0,0,2},"TEST RANDOM",true,0x004C,-72}};
            A page(input,size,wifi,ble,recorder,networks.store(),nullptr,&radios.store(),&radios.pins());
            page.measuredHistory(true);page.open(A::History);
            Labels empty;page.paint(empty,size,page.theme());
            assert(empty.has("PICK A DEVICE") && empty.has("NO DEVICES HEARD") && !empty.has("GONE"));
            assert(radios.pass(samples,2,1000));page.tick(2000);page.perform(A::OpenBase+1);
            assert(page.page()==A::Device && page.tab()==1);
            page.perform(A::Navigate);assert(page.page()==A::Devices);
            page.open(A::Devices);page.perform(A::OpenBase);
            const auto key=page.vendorKey();assert(key==lookout::vendor::key(samples[0].address));
            page.vendorResult({key,"TestVendor"});
            Labels detail;page.paint(detail,size,page.theme());
            assert(detail.has("ADDR VENDOR") && detail.has("TestVendor"));
            assert(detail.has("ADVERTISED COMPANY") && detail.has("NONE"));
            page.open(A::Devices);page.perform(A::OpenBase+1);
            assert(page.vendorKey()==0);
            page.vendorResult({key,"TestVendor"});
            Labels random;page.paint(random,size,page.theme());
            assert(!random.has("TestVendor") && random.has("PRIVATE ADDRESS"));
            assert(random.has("ADVERTISED COMPANY") && random.has("APPLE (0x004C)") && random.cut==0);
        }
        {   // A PROBES row shows the maker of the device asking and, under it, the network asked for.
            const bool narrow=size.width<400;
            const core::WatchEntry marked[]={{{4,0,0,0,1},"MARK",40},{{4,0,0,0,2},"TEST WATCH 14C",40}};
            core::Watchlist list;list.entries=marked;list.count=2;
            core::ProbeTracker askers;askers.watch(&list);
            const core::ProbeTracker::Sighting asking[]={
                {{4,0,0,0,3,8},"",false,core::noCompany,-40},              // a maker's address, asking for any network
                {{4,0,0,0,1,5},"DESK NET",false,core::noCompany,-48},      // the same maker, on the watchlist under a short entry
                {{4,0,0,0,2,6},"TWELVE CHARS",false,core::noCompany,-58},  // the same maker, the longest name kept, the longest entry
                {{2,0,0,0,0,7},"SHED NET",true,core::noCompany,-68}};      // a made-up address: no maker
            assert(askers.pass(asking,4,1000));
            A page(input,size,wifi,ble,recorder,networks.store(),nullptr,nullptr,nullptr,&askers.store());
            page.hosted(true);page.watchlist(&list);page.open(A::Probes);page.tick(2000);
            auto theme=page.theme();theme.textScale=2;
            const auto starting=[](const Labels& l,const char* start,int scale) {
                int found=0;
                for(int i=0;i<l.count && i<96;++i)if(!std::strncmp(l.seen[i],start,std::strlen(start)) && l.scales[i]==scale)++found;
                return found;
            };
            // The network asked for, small, under who asked. A narrow screen has no room for the
            // longest watchlist entry beside the longest name.
            const auto asked=[&](const Labels& l,const char* ago) {
                char line[4][48];
                std::snprintf(line[0],48,"ANY NETWORK  %s",ago);std::snprintf(line[1],48,"MARK  DESK NET  %s",ago);
                std::snprintf(line[2],48,"%sTWELVE CHARS  %s",narrow?"":"TEST WATCH 14C  ",ago);std::snprintf(line[3],48,"SHED NET  %s",ago);
                for(const auto& each:line)if(l.scaleOf(each)!=1)return false;
                return true;
            };
            Labels before;page.paint(before,size,theme);
            // Until the card answers, the address's prefix stands for the maker; a made-up address reads RANDOM.
            assert(before.cut==0 && asked(before,"0 s AGO") && starting(before,"04:00:00",2)==3 && before.scaleOf("RANDOM")==2);
            // The list asks for one maker's name; every row with that prefix takes the answer.
            const auto key=page.vendorKey();
            assert(key && key==lookout::vendor::key(asking[0].address) && key==lookout::vendor::key(asking[2].address));
            page.vendorResult({key,"Test Vendor Works Incorporated"});
            Labels after;page.paint(after,size,theme);
            assert(after.cut==0 && asked(after,"0 s AGO") && starting(after,"Test Vendor",2)==3 && starting(after,"04:00:00",2)==0 && after.scaleOf("RANDOM")==2);
            assert(page.vendorKey()==0);                                   // Nothing more to ask: a made-up address is never looked up.
            // The longest small lines there can be still fit: five figures of seconds, beside -100 dBm.
            const core::ProbeTracker::Sighting faint[]={
                {{4,0,0,0,3,8},"",false,core::noCompany,-100},{{4,0,0,0,1,5},"DESK NET",false,core::noCompany,-100},
                {{4,0,0,0,2,6},"TWELVE CHARS",false,core::noCompany,-100},{{2,0,0,0,0,7},"SHED NET",true,core::noCompany,-100}};
            assert(askers.pass(faint,4,2000) && askers.pass(faint,0,2000+12345000u));
            page.tick(2000+12345000u);
            Labels aged;page.paint(aged,size,theme);
            assert(aged.cut==0 && aged.has("-100 dBm") && asked(aged,"12345 s AGO") && starting(aged,"Test Vendor",2)==3);
        }
        app.open(A::Networks);
        auto networkTheme=app.theme();networkTheme.textScale=2;
        Labels networkList;app.paint(networkList,size,networkTheme);
        assert(networkList.scaleOf("BENCH AP")==2 && networkList.has("OPEN  CH6") && networkList.has("-54 dBm"));   // the figure sits beside the bars
        {   // A network row carries its signal as bars, and the figure takes the bars' colour.
            const auto& row=app.listModel().rows[0];
            assert(row.signalBars==skateboard::lastSignalBars(-54) && row.signalRole==skateboard::lastSignalBarRole(-54,true) &&
                   row.subtitle && row.value && !std::strcmp(row.value,"-54 dBm"));
        }
        app.perform(A::OpenBase+1);
        Labels networkDetail;app.paint(networkDetail,size,networkTheme);
        assert(networkDetail.has("ABCDEFGHIJ") && networkDetail.has("0123456789") &&
               networkDetail.has("KLMNOPQRST") && networkDetail.has("UV"));
        const core::NetworkTracker::Sighting similar[]={
            {{2,0,0,0,0,1},"AXON-SYNTH",6,20,0,-54},
            {{2,0,0,0,0,2},"AXONXSYNTH",36,20,0,-62}};
        assert(networks.pass(similar,2,1100));
        app.open(A::Networks);
        Labels names;app.paint(names,size,networkTheme);
        assert(names.scaleOf("AXON-SYNTH")==2 && names.scaleOf("AXONXSYNTH")==2);
        app.open(A::Probes);
        for(int sort=0;sort<3;++sort) {
            auto theme=app.theme();theme.textScale=2;
            Labels labels;app.paint(labels,size,theme);
            // Who asked: RANDOM for a made-up address; otherwise the address's prefix until a maker's name is held.
            assert(labels.cut==0 && labels.scaleOf("RANDOM")==2 && labels.scaleOf("02:00:00")==2);
            assert(labels.scaleOf("ANY NETWORK  0 s AGO")==1 && labels.scaleOf("BENCH AP  0 s AGO")==1);
            assert(!labels.has("-54dBm") && !labels.has("-61dBm"));
            assert(labels.strongBars==lastSignalBars(-54) && labels.mediumBars==lastSignalBars(-61));
            app.perform(A::SortNext);
        }
        auto probePoint=middle(app.list().rowControl(app.contentSize(),0).rect);
        probePoint.x+=app.origin().x;
        probePoint.y+=app.origin().y;
        const auto generation=input.generation();
        assert(app.dispatch({PointerPhase::Down,probePoint,generation},true)==0);
        const auto probeAction=app.dispatch({PointerPhase::Up,probePoint,generation},true);
        assert(probeAction==A::OpenBase);
        app.perform(probeAction);
        Labels probeDetail;app.paint(probeDetail,size,app.theme());
        assert(probeDetail.has("SIGNAL") && (probeDetail.has("-54 dBm") || probeDetail.has("-61 dBm")));
        app.open(A::Channels);app.tick(2000);
        for(int scale:{1,2}) {
            auto theme=app.theme();theme.textScale=scale;
            Labels labels;app.paint(labels,size,theme);
            assert(labels.cut==0 && labels.has("2.4 GHz") && labels.has("CH 6 / 1 NETWORK"));
            for(int channel=1;channel<=13;++channel) {
                char label[4];std::snprintf(label,sizeof label,"%d",channel);
                assert(labels.has(label) && labels.lastScale(label)==scale);
                assert(labels.lastBox(label).y==labels.lastBox("13").y);
            }
        }
        // Hit the second displayed band tab and a channel inside the plot.
        app.perform(A::TabBase+1);
        for(int scale:{1,2}) {
            auto theme=app.theme();theme.textScale=scale;
            Labels labels;app.paint(labels,size,theme);
            assert(labels.cut==0);
            for(const char* channel:{"36","40","44","48","52","56","60"}) {
                assert(labels.lastScale(channel)==scale);
                assert(labels.lastBox(channel).y==labels.lastBox("60").y);
            }
            const auto caption=labels.lastBox("2.4 GHz");
            assert(caption.h && caption.y+caption.h<=labels.lastBox("36").y);
        }
        const auto origin=app.origin();
        const Point channel{origin.x+42+(app.contentSize().width-46)*3/16,origin.y+chrome(app.contentSize()).body.y+48};
        assert(app.hits(size).at(channel)==A::ChannelBase+1);
        const auto gen=input.generation();
        assert(app.dispatch({PointerPhase::Down,channel,gen},true)==0);
        const auto selected=app.dispatch({PointerPhase::Up,channel,gen},true);
        assert(selected==A::ChannelBase+1);app.perform(selected);
        assert(networks.pass(aps,2,3500));app.tick(4000);
        app.open(A::Waterfall);assert(app.tab()==1);app.tick(16000);
        for(int scale:{1,2}) {
            auto theme=app.theme();theme.textScale=scale;
            Labels labels;app.paint(labels,size,theme);
            assert(labels.cut==0 && labels.has("WATERFALL") && labels.has("NEWEST AT TOP"));
            assert(labels.has("40") && labels.has("0-8+ NETWORKS") && labels.lastScale("12s")==scale);
        }
        app.open(A::Channels);assert(app.tab()==1);
        Labels selectedChart;app.paint(selectedChart,size,app.theme());
        assert(selectedChart.has("CH 40 / 0 NETWORKS"));
        // Missing publications must age out current channel counts.
        app.tick(36000);
        Labels staleChart;app.paint(staleChart,size,app.theme());
        assert(staleChart.has("STALE DATA") && staleChart.has("NO SAMPLES"));
        app.open(A::Waterfall);
        Labels staleHistory;app.paint(staleHistory,size,app.theme());
        assert(staleHistory.has("STALE"));
        assert(networks.pass(aps,2,37000));app.tick(38000);
        app.open(A::Channels);app.perform(A::TabBase);
        Labels restored;app.paint(restored,size,app.theme());
        assert(restored.has("CH 6 / 1 NETWORK") && !restored.has("STALE DATA"));
        app.perform(A::TabBase+1);
        app.perform(A::ChannelBase);
        Labels highRestored;app.paint(highRestored,size,app.theme());
        assert(highRestored.has("CH 36 / 1 NETWORK"));
        auto pan=[&](bool left) {
            const auto hits=app.hits(size);
            Point first{},last{};bool found=false;
            for(int y=0;y<size.height && !found;++y)for(int x=0;x<size.width;++x) {
                const auto action=hits.at({x,y});
                if(action<A::ChannelBase || action>=A::ChannelBase+A::surveyHighChannels.size())continue;
                if(!found)first={x,y};
                last={x,y};found=true;
            }
            assert(found && last.x>first.x);
            const Point start=left?last:first,end=left?first:last;
            const auto gen=input.generation();
            assert(app.dispatch({PointerPhase::Down,start,gen},true)==0);
            const auto move=app.dispatch({PointerPhase::Move,end,gen},true);
            if(move){assert(move==A::PanChannels);app.perform(move);}
            const auto up=app.dispatch({PointerPhase::Up,end,gen},true);
            assert(up==A::EndChannelPan);app.perform(up);
        };
        pan(true);
        Labels moved;app.paint(moved,size,app.theme());
        assert(!moved.has("36") && !moved.has(">") && !moved.has("<"));
        app.open(A::Waterfall);
        for(int i=0;i<5;++i)pan(true);
        Labels last;app.paint(last,size,app.theme());assert(last.has("165") && !last.has("36"));
        const auto endHits=app.hits(size);
        const skateboard::Hit* endHit=nullptr;
        for(int y=0;y<size.height && !endHit;++y)for(int x=0;x<size.width && !endHit;++x){
            const auto* hit=endHits.find({x,y});
            if(hit && hit->action==A::ChannelBase+A::surveyHighChannels.size()-1)endHit=hit;
        }
        assert(endHit);
        const Point tap{endHit->rect.x+endHit->rect.w/2,endHit->rect.y+endHit->rect.h/2};
        const auto tapGeneration=input.generation();
        assert(!app.dispatch({PointerPhase::Down,tap,tapGeneration},true));
        const auto action=app.dispatch({PointerPhase::Up,tap,tapGeneration},true);
        assert(action==endHit->action);app.perform(action);
        app.open(A::Channels);
        Labels shared;app.paint(shared,size,app.theme());assert(shared.has("165") && shared.has("CH 165 / 0 NETWORKS"));
        for(int i=0;i<5;++i)pan(false);
        Labels first;app.paint(first,size,app.theme());assert(first.has("36") && !first.has("165"));

    }
    // Manufacturer fallback is descriptive, not an invented advertised name.
    assert(!std::strcmp(bleRowLabel(nullptr,0x004C),"APPLE"));
    assert(!std::strcmp(bleRowLabel("",0x0075),"SAMSUNG"));
    assert(!std::strcmp(bleRowLabel("",0xFFFF),"UNNAMED"));
    assert(!std::strcmp(bleRowLabel("",0x1234),"UNNAMED"));
    for(Size size:{Size{480,320},Size{320,480}}) {
        struct Case {const char* name;uint16_t company;const char* label;};
        for(const Case c: {Case{"",0x004C,"APPLE"},Case{"",0x0075,"SAMSUNG"},
                           Case{"",0x1234,"UNNAMED"},Case{"BENCH TAG",0x004C,"BENCH TAG"}}) {
            Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);
            recon::NetworkStore networks;core::DeviceTracker devices;
            const core::DeviceTracker::Sighting heard{{0x02,0,0,0,0,1},c.name,true,c.company,-45};
            assert(devices.pass(&heard,1,1000));
            A app(input,size,wifi,ble,recorder,networks,nullptr,&devices.store(),&devices.pins());
            app.open(A::Devices);Labels labels;app.paint(labels,size,app.theme());
            assert(labels.cut==0 && labels.has(c.label));
            assert(!labels.has("IPHONE") && !labels.has("PHONE"));
            // The tracker still holds the original name and matching evidence.
            auto lease=devices.store().acquire();assert(lease && !std::strcmp(lease->rows[0].name,c.name));
            assert(lease->rows[0].watch==0 && lease->rows[0].hit==0);
            if(c.company==0x004C && !c.name[0]) {
                app.perform(A::Find);assert(app.page()==A::Search);
                for(const char* key:{"a","p","p","l","e","OK"}) {
                    bool found=false;
                    for(std::size_t i=0;;++i) {
                        const auto control=app.reconKeyControl(i);if(!control.action)break;
                        if(control.label && !std::strcmp(control.label,key)){app.perform(control.action);found=true;break;}
                    }
                    assert(found);
                }
                assert(app.page()==A::Devices && app.shown()==1);
                Labels found;app.paint(found,size,app.theme());assert(found.has("APPLE"));
            }
        }
    }
    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);
        recon::NetworkStore networks;core::DeviceTracker devices;
        const core::DeviceTracker::Sighting heard[]={
            {{0x02,0,0,0,0,1},"",true,0x0075,-40},
            {{0x02,0,0,0,0,2},"",true,0x004C,-50},
            {{0x02,0,0,0,0,3},"BENCH TAG",true,0x004C,-60}};
        assert(devices.pass(heard,3,1000));
        A app(input,size,wifi,ble,recorder,networks,nullptr,&devices.store(),&devices.pins());
        app.open(A::Devices);app.perform(A::SortNext);
        assert(app.tab()==1 && app.item(0)==1 && app.item(1)==2 && app.item(2)==0);
    }
    // Each row says which Bluetooth it was heard by; each has FIND, one known only by Classic too (its readings are a node's).
    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);
        recon::NetworkStore networks;core::DeviceTracker devices;
        core::DeviceTracker::Sighting heard[3]={
            {{0x02,0,0,0,0,1},"BENCH TAG",true,0x004C,-40},
            {{0x02,0,0,0,0,2},"BENCH MODULE",false,core::noCompany,-50},
            {{0x02,0,0,0,0,3},"BENCH BOTH",false,core::noCompany,-60}};
        heard[1].classic=true;heard[1].lowEnergy=false;heard[2].classic=true;
        assert(devices.pass(heard,3,1000));
        const auto content=navBarContent(size);
        A app(input,content,wifi,ble,recorder,networks,nullptr,&devices.store(),&devices.pins());
        app.hosted(true);app.measuredHistory(true);app.huntTab(true);app.open(A::Devices);
        const char* const says[3]={"BLE RANDOM  0 s AGO","BT PUBLIC  0 s AGO","BLE+BT PUBLIC  0 s AGO"};
        for(int i=0;i<3;++i)assert(!std::strcmp(app.listModel().rows[i].subtitle,says[i]));
        const char* const radio[3]={"BLE","BT CLASSIC","BLE + CLASSIC"};
        for(int i=0;i<3;++i) {
            app.open(A::Devices);app.perform(static_cast<skateboard::Action>(A::OpenBase+i));
            assert(!std::strcmp(app.fieldValue("RADIO"),radio[i]) && app.huntable()!=nullptr);
        }
    }
    // A list rests under a finger and for a moment after a scroll: new readings do not move its rows, and then they do.
    {
        Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);
        recon::NetworkStore networks;core::DeviceTracker devices;constexpr int many=20;
        core::DeviceTracker::Sighting heard[many];char names[many][8];
        const auto hear=[&](bool turned,uint32_t at) {
            for(int i=0;i<many;++i){std::snprintf(names[i],sizeof names[i],"DEV %02d",i);heard[i]=core::DeviceTracker::Sighting{{0x02,0,0,0,0,uint8_t(i+1)},names[i],false,core::noCompany,int8_t(turned?-90+i:-40-i)};}
            assert(devices.pass(heard,many,at));
        };
        const Size size{480,274};hear(false,1000);
        A app(input,size,wifi,ble,recorder,networks,nullptr,&devices.store(),&devices.pins());
        app.hosted(true);app.measuredHistory(true);app.open(A::Devices);app.tick(2000);
        const auto send=[&](PointerPhase phase,Point at){if(const auto action=app.dispatch({phase,at,input.generation()},true))app.perform(action);};
        const auto first=[&]{return std::string(app.listModel().rows[0].label);};
        const Rect v=app.scrollViewport();const Point low{v.x+v.w/2,v.y+v.h-6},high{low.x,v.y+6};
        send(PointerPhase::Down,low);send(PointerPhase::Move,high);
        const std::string row=first();assert(app.scrollOffset()>0);
        hear(true,3000);app.tick(4000);assert(first()==row);                   // Under the finger.
        send(PointerPhase::Up,high);app.tick(5400);assert(first()==row);       // And for a moment after it.
        app.tick(5500);assert(first()!=row);                                   // Then what it missed, without waiting for the next beat.
        hear(false,6500);app.tick(8000);assert(first()==row);                  // Untouched, it goes on as it did.
        // A tap alone holds it only while the finger is there.
        send(PointerPhase::Down,low);hear(true,9000);app.tick(10000);assert(first()==row);
        send(PointerPhase::Cancel,low);app.tick(10050);assert(first()!=row);
        // A touch whose end never came does not hold it for good.
        send(PointerPhase::Down,low);const auto now=first();hear(false,11000);app.tick(12000);assert(first()==now);app.tick(20100);assert(first()!=now);
    }
    // RSSI 127 is unavailable, not the strongest possible signal.
    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);
        recon::NetworkStore networks;core::DeviceTracker devices;
        core::DeviceTracker::Sighting unknown{{0x02,0,0,0,0,1},"NO RSSI",true,0x004C,core::unavailableBleSignal};
        core::DeviceTracker::Sighting valid{{0x02,0,0,0,0,2},"REAL RSSI",true,0x0075,-55};
        const core::DeviceTracker::Sighting first[]={unknown,valid};assert(devices.pass(first,2,1000));
        const auto content=navBarContent(size);const auto productTheme=sized(slick,size);
        A app(input,content,wifi,ble,recorder,networks,nullptr,&devices.store(),&devices.pins());
        app.hosted(true);app.measuredHistory(true);app.open(A::Devices);
        assert(app.shown()==2 && app.item(0)==1 && app.item(1)==0); // Unknown remains visible, after real RSSI.
        Labels list;app.paint(list,content,productTheme);
        assert(list.has("--") && !list.has("127dBm") && list.scaleOf("--")==productTheme.textScale);
        {   // Devices use the network row: bars and a figure where a signal was read, neither where it was not.
            const auto& heard=app.listModel().rows[0];const auto& unread=app.listModel().rows[1];
            assert(heard.signalBars>=1 && heard.subtitle && heard.value && std::strstr(heard.value," dBm") && list.has(heard.value));
            assert(unread.signalBars<0 && unread.subtitle && !std::strcmp(unread.value,"--"));
        }
        app.perform(A::OpenBase+1); // The unavailable reading.
        assert(app.historySamples()==1 && !app.historyModel().samples[0].present);
        bool sawNoSignal=false;
        for(int step=0;step<8;++step) {
            Labels detail;app.paint(detail,content,productTheme);assert(!detail.has("127 dBm"));
            if(detail.has("NO SIGNAL")){assert(detail.scaleOf("NO SIGNAL")==productTheme.textScale);sawNoSignal=true;break;}
            const auto viewport=app.scrollViewport();const auto generation=input.generation();
            const Point start{viewport.x+viewport.w/2,viewport.y+viewport.h-5},end{start.x,viewport.y+5};
            for(const auto event:{PointerEvent{PointerPhase::Down,start,generation},PointerEvent{PointerPhase::Move,end,generation},PointerEvent{PointerPhase::Up,end,generation}}) {
                if(const auto action=app.dispatch(event,true))app.perform(action);
            }
        }
        assert(sawNoSignal);
        unknown.signal=-62;assert(devices.pass(&unknown,1,3000));app.tick(3000);
        auto count=app.historySamples();assert(count>=2 && app.historyModel().samples[count-1].present && app.historyModel().samples[count-1].value==-62);
        unknown.signal=core::unavailableBleSignal;assert(devices.pass(&unknown,1,6000));app.tick(6000);
        count=app.historySamples();assert(!app.historyModel().samples[count-1].present);
    }
    // The stubs themselves are callable and empty.
    {lookout::hal_wifi::Radio wifi;lookout::hal_ble::Radio ble;wifi.scan(true);wifi.survey(true);wifi.capture(true,6);wifi.bands(lookout::hal_wifi::Bands::High);ble.scan(true);ble.minimumSignal(-70);}
    // The mock tables are what the pages assume: strongest first, and every client and probe points at a real entry.
    for(std::size_t i=1;i<recon::networks.size();++i)assert(recon::networks[i-1].signal>=recon::networks[i].signal);
    for(std::size_t i=1;i<recon::devices.size();++i)assert(recon::devices[i-1].signal>=recon::devices[i].signal);
    for(const auto& c:recon::clients)assert(c.network<static_cast<int>(recon::networks.size()));
    for(const auto& p:recon::probes)assert(p.client<recon::clients.size());

    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;CountingWifi wifi;CountingBle ble;lookout::RecorderJob recorder(wifi);lookout::MockScanner scanner;A app(input,size,wifi,ble,recorder,scanner.store());assert(app.valid());
        uint16_t strip[480*8];NullDisplay display;Runtime runtime(app,size,strip,480*8);uint32_t now=0;
        auto settle=[&](){for(int i=0;runtime.busy();++i){assert(i<400);runtime.step(now,display);}};
        auto tap=[&](Rect r){const auto g=input.generation();runtime.pointer({PointerPhase::Down,middle(r),g});runtime.pointer({PointerPhase::Up,middle(r),g});settle();};
        auto at=[&](Rect r){r.x+=app.origin().x;r.y+=app.origin().y;return r;};
        auto row=[&](std::size_t i){return at(app.list().rowControl(app.contentSize(),i).rect);};
        auto setting=[&](std::size_t i){return at(app.settings().rowLayout(app.contentSize(),i).row);};
        auto tab=[&](std::size_t i){return app.frame().tabControl(size,i).rect;};
        auto chip=[&](){return app.frame().chipControl(size).rect;};
        // SORT is the first button on a list; each tap steps to the next order.
        auto sortTo=[&](uint8_t order){for(int i=0;i<4 && app.tab()!=order;++i)tap(tab(0));assert(app.tab()==order);};
        auto beat=[&](){now+=2000;scanner.step(now);runtime.step(now,display);settle();};
        auto drawn=[&](){Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l;};
        auto show=[&](A::Page page){app.open(page);runtime.resize(size);settle();return drawn();};
        assert(runtime.start());settle();

        // Every page lays out with no label cut off, on every tab it has.
        for(uint32_t page=A::Networks;page<A::PageCount;++page) if(page!=A::Network && page!=A::Client && page!=A::Probe && page!=A::Device) {
            show(static_cast<A::Page>(page));
            // Every tab label fits at body size, so a tab row never mixes sizes.
            for(std::size_t i=0;i<app.frameModel().tabCount;++i) {
                Rect face=tab(i);
                if(app.frameModel().tabStyle==TabStyle::Buttons)face={face.x+7,face.y+3,face.w-14,face.h-7};   // inside the outline
                assert(fitScale(face,app.frameModel().tabs[i].label,app.theme().textScale)==app.theme().textScale);
            }
            for(std::size_t i=0;i<app.frameModel().tabCount;++i){tap(tab(i));drawn();}
        }

        // NETWORKS: every mock network, strongest first, under a SORT button and a FIND button.
        const auto networks=show(A::Networks);
        assert(app.shown()==recon::networks.size() && app.item(0)==0 && networks.has("NET 01") && networks.has("SORT: SIGNAL") && networks.has("FIND"));
        assert(app.frameModel().tabStyle==TabStyle::Buttons && app.frameModel().tabCount==2 && app.frameModel().tab==2);   // buttons, none highlighted
        assert(networks.scaleOf("NET 01")==app.theme().textScale);
        tap(tab(0));assert(app.tab()==1 && drawn().has("SORT: NAME"));           // one tap: the next order
        assert(!std::strcmp(recon::networks[app.item(0)].name,"CAFE") && !recon::networks[app.item(app.shown()-1)].name[0]);
        tap(tab(0));assert(app.tab()==2 && drawn().has("SORT: CH"));
        for(std::size_t i=1;i<app.shown();++i)assert(recon::networks[app.item(i-1)].channel<=recon::networks[app.item(i)].channel);
        tap(tab(0));assert(app.tab()==0 && app.item(0)==0);                      // and round to the first again
        // It scrolls by dragging, and a drag opens nothing.
        assert(app.scrollLimit()>0 && app.scrollOffset()==0);
        {const Rect view=app.scrollViewport();const auto g=input.generation();const int x=view.x+view.w/2;
         runtime.pointer({PointerPhase::Down,{x,view.y+view.h-10},g});
         for(int y=view.y+view.h-20;y>view.y+10;y-=10){runtime.pointer({PointerPhase::Move,{x,y},g});settle();}
         runtime.pointer({PointerPhase::Up,{x,view.y+10},g});settle();}
        assert(app.scrollOffset()>0 && app.page()==A::Networks);
        tap(tab(0));assert(app.scrollOffset()==0);sortTo(0);                     // a new order starts from the top

        // A row opens that network: INFO from the table, its own CLIENTS, and a SIGNAL graph.
        tap(row(0));assert(app.page()==A::Network && app.network()==0 && app.tab()==0);
        const auto info=drawn();assert(info.has("NET 01") && info.has("BSSID") && info.has("02:00:5E:10:25:5B") && info.has("INFO") && info.has("CLIENTS"));
        tap(tab(1));assert(app.shown()==3);                                     // three mock clients are on network 0
        for(std::size_t i=0;i<app.shown();++i)assert(recon::clients[app.item(i)].network==0);
        tap(row(1));assert(app.page()==A::Client && drawn().has("ADDRESS") && drawn().has("02:00:C1:32:2B:90"));
        tap(chip());assert(app.page()==A::Network && app.tab()==1);             // back to where the client was opened from
        tap(tab(2));drawn();
        tap(chip());assert(app.page()==A::Networks);

        // FIND: the second button on NETWORKS opens the keyboard; typing filters the list by name.
        show(A::Networks);
        tap(tab(1));assert(app.page()==A::Search && drawn().has("FIND"));
        // Type "NET" then accept; the list keeps only names containing it.
        for(const char* ch:{"n","e","t"})tap(at(reconKey(app,ch)));
assert(drawn().has("net"));                                   // the text box shows the query
        {Rect box=app.keyboardLayout().value;box.x+=app.origin().x;box.y+=app.origin().y;const auto f=app.frame().layout(size);
         assert(intersect(box,f.header).h==0 && box.y>=f.header.y+f.header.h);}   // and it is not hidden under the header
        tap(at(reconKey(app,"OK")));assert(app.page()==A::Networks);
        for(std::size_t i=0;i<app.shown();++i){const char* nm=recon::networks[app.item(i)].name;
            bool hit=false;for(const char* a=nm;*a;++a)if((a[0]|32)=='n'&&(a[1]|32)=='e'&&(a[2]|32)=='t'){hit=true;break;}assert(hit);}
        const std::size_t found=app.shown();assert(found>0 && found<recon::networks.size());
        // The button now shows the search in force, highlighted; the order can still be changed under it.
        assert(drawn().has("net x") && app.frameModel().tab==1);
        tap(tab(0));assert(app.tab()==1 && app.shown()==found);sortTo(0);
        // A tap on it clears the search and brings the whole list back.
        tap(tab(1));assert(app.page()==A::Networks && app.shown()==recon::networks.size() && drawn().has("FIND") && app.frameModel().tab==2);

        // WIFI FILTER narrows NETWORKS, and tells the radio about the band.
        show(A::WifiFilter);
        tap(setting(1));assert(app.wifiFilter().security==1 && app.shown()==3 && drawn().has("3/12"));   // OPEN only
        tap(setting(0));assert(app.wifiFilter().band==1 && wifi.bandCalls==1 && app.shown()==2);         // and 2.4 GHz only
        show(A::Networks);assert(app.shown()==2);
        for(std::size_t i=0;i<app.shown();++i)assert(!std::strcmp(recon::networks[app.item(i)].security,"OPEN") && recon::networks[app.item(i)].channel<=14);
        show(A::WifiFilter);tap(setting(0));tap(setting(0));tap(setting(1));tap(setting(1));
        assert(app.wifiFilter().band==0 && app.wifiFilter().security==0 && wifi.bandCalls==3);
        tap(setting(2));assert(!app.wifiFilter().hidden && app.shown()==recon::networks.size()-2);       // two hide their name
        tap(setting(2));

        // CLIENTS and PROBES: lists that open a detail page.
        const auto clients=show(A::Clients);assert(app.shown()==recon::clients.size() && clients.has("31:0A:4F") && clients.has("SORT: SIGNAL") && app.frameModel().tabCount==1);
        sortTo(1);assert(drawn().has("SORT: RECENT"));for(std::size_t i=1;i<app.shown();++i)
            assert(recon::secondsSince(recon::clients[app.item(i-1)].signal,0,app.item(i-1))<=recon::secondsSince(recon::clients[app.item(i)].signal,0,app.item(i)));
        tap(row(0));assert(app.page()==A::Client);tap(chip());assert(app.page()==A::Clients);
        show(A::Probes);assert(app.shown()==recon::probes.size() && app.item(0)==5);                     // the strongest probe
        tap(row(0));assert(app.page()==A::Probe);
        const auto probe=drawn();assert(probe.has("ASKED FOR") && probe.has("NET 22"));
        tap(chip());assert(app.page()==A::Probes);

        // CHANNELS and WATERFALL ask for the survey, not the scan.
        const int surveys=wifi.surveyOn;
        const auto low=show(A::Channels);assert(wifi.surveyOn==surveys+1 && low.has("CH 1-13, % BUSY"));
        tap(tab(1));assert(drawn().has("CH 36-161, % BUSY"));
        show(A::Waterfall);assert(wifi.surveyOn==surveys+2);
        beat();drawn();

        // CAPTURE: START and STOP reach the radio; the counters move while it runs.
        show(A::Capture);assert(!app.capturing() && drawn().has("IDLE") && drawn().has("START"));
        const int captures=wifi.captureOn;
        tap(app.frame().primaryControl(size).rect);assert(app.capturing() && wifi.captureOn==captures+1);
        beat();beat();assert(app.packets()==74);
        const auto capture=drawn();assert(capture.has("CAPTURING") && capture.has("74") && capture.has("STOP") && capture.has("CAP-01"));
        // The recorder is a job: it keeps going while another page is open, and the page shows it again on return.
        show(A::Networks);assert(app.capturing() && recorder.active() && wifi.captureOff==captures);
        beat();assert(app.packets()==111);
        show(A::Capture);assert(drawn().has("CAPTURING") && drawn().has("111"));
        tap(app.frame().primaryControl(size).rect);assert(!app.capturing() && wifi.captureOff==captures+1 && drawn().has("IDLE"));

        // DEVICES: the BLE list, its sort header, one device's INFO and SIGNAL.
        const int bleScans=ble.scanOn;
        const auto devices=show(A::Devices);assert(ble.scanOn==bleScans+1 && app.shown()==recon::devices.size() && devices.has("WATCH 01") && devices.has("UNNAMED"));
        sortTo(1);assert(!std::strcmp(recon::devices[app.item(0)].name,"BUDS 02"));
        sortTo(0);tap(row(0));assert(app.page()==A::Device && app.device()==0);
        const auto device=drawn();assert(device.has("WATCH 01") && device.has("ADDR TYPE") && device.has("RANDOM"));
        tap(tab(1));drawn();tap(chip());assert(app.page()==A::Devices);
        // BLE FILTER narrows DEVICES and tells the radio the minimum.
        show(A::BleFilter);
        tap(setting(0));assert(app.bleFilter().namedOnly && app.shown()==8 && drawn().has("8/12"));
        const Rect step=setting(1);
        tap({step.x+step.w-30,step.y,30,step.h});assert(app.bleFilter().minimum==-80 && ble.minimumCalls==1 && ble.minimum==-80);
        tap({step.x+step.w-30,step.y,30,step.h});assert(app.bleFilter().minimum==-70 && app.shown()<8);
        const std::size_t kept=app.shown();
        show(A::Devices);assert(app.shown()==kept);
        for(std::size_t i=0;i<app.shown();++i)assert(recon::devices[app.item(i)].name[0]);
        // HISTORY shows the last device opened.
        assert(show(A::History).has("WATCH 01"));

        // Hosted: the first page's arrow asks the host to close; deeper pages go back themselves.
        app.hosted(true);show(A::Networks);
        assert(app.frameModel().back && app.frameModel().navigate==exitAction);
        tap(row(0));assert(app.frameModel().navigate==A::Navigate);
        // Everything open() started, close() stopped.
        app.close();
        assert(wifi.scanOn==wifi.scanOff && wifi.surveyOn==wifi.surveyOff && ble.scanOn==ble.scanOff && wifi.scanOn>0 && ble.scanOn>0);
        std::printf("recon at %dx%d: lists, sort headers, details, filters, charts, capture and radio stubs hold; no label cut off\n",size.width,size.height);
    }
}
