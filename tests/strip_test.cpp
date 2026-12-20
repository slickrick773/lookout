// The picture must not depend on how tall the strips are: every page drawn in 8-row strips,
// 32-row strips and one whole-screen strip has to come out pixel for pixel the same. This is
// what lets the strip painter skip work that falls outside a strip.
#include "lookout_app.h"
#include "network_tracker.h"
#include "device_tracker.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace skateboard;
namespace {
struct Capture final : Display {
    Size size;std::vector<uint16_t> image;
    explicit Capture(Size s):size(s),image(static_cast<std::size_t>(s.width)*s.height,0xDEAD) {}
    bool write(Rect r,const uint16_t* pixels) override {
        for(int y=0;y<r.h;++y)for(int x=0;x<r.w;++x)image[static_cast<std::size_t>(r.y+y)*size.width+r.x+x]=pixels[y*r.w+x];
        return true;
    }
};
std::vector<uint16_t> draw(const Application& app,Size size,int rows) {
    Capture out(size);std::vector<uint16_t> strip(static_cast<std::size_t>(size.width)*rows);
    Renderer renderer(strip.data(),strip.size());
    assert(renderer.begin(app,size,app.theme(),rows));
    while(renderer.busy())assert(renderer.step(out)!=Step::Retry);
    return out.image;
}
}
int main() {
    using K=lookout::LookoutApp;using R=lookout::ReconApp;namespace h=lookout::handheld;namespace recon=lookout::recon;
    using S=lookout::NetworkTracker::Sighting;
    // Made-up networks, two of them from a maker on the list, so that every page has rows to draw.
    static lookout::NetworkTracker tracker;
    static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"}};
    static const recon::Watchlist list{entries,1};
    tracker.watch(&list);
    const S heard[]={{{0x02,0,0x5E,0,0,1},"ALPHA",1,20,1,-41},{{0x02,0,0x5E,0,0,2},"BRAVO",6,20,1,-58},{{0x02,0,0x5E,0,0,3},"",36,80,1,-66},
                     {{0x0A,0x0B,0x0C,0,0,4},"CAM 4",11,20,1,-49},{{0x0A,0x0B,0x0C,0,0,5},"",149,80,1,-72}};
    assert(tracker.pass(heard,5,0));
    int pages=0;
    for(Size size:{Size{480,320},Size{320,480}}) {
        lookout::DeviceTracker devices;Input input;K app(input,size,{&tracker.store(),&tracker.pins(),&devices.store(),nullptr,&list});assert(app.valid());
        app.power({64,false,false,1});
        auto same=[&](const char* name) {
            const auto whole=draw(app,size,size.height),tall=draw(app,size,32),thin=draw(app,size,8),odd=draw(app,size,13);
            if(whole!=tall || whole!=thin || whole!=odd){std::printf("  %s at %dx%d differs between strip heights\n",name,size.width,size.height);assert(false);}
            ++pages;
        };
        auto go=[&](Action action){app.perform(action);};
        app.tick(2000);                                              // The match raises its notice: the bar is drawn over every page below.
        assert(app.alertShowing());
        same("home, notice");go(K::DismissAlert);same("home");
        go(K::BarNearby);same("nearby: networks");                    // Straight onto a list.
        assert(app.child()==K::Recon && app.recon().page()==R::Networks && app.recon().frameModel().tabCount==4);
        // The row of buttons keeps one text size whatever is tapped: every label it can show is short enough.
        for(int order=0;order<4;++order) {
            for(std::size_t i=0;i<4;++i)assert(std::strlen(app.recon().frameModel().tabs[i].label)<=8);
            go(R::SortNext);
        }
        go(R::ChooseList);same("nearby lists");go(K::BleBase);for(int order=0;order<4;++order){for(std::size_t i=0;i<4;++i)assert(std::strlen(app.recon().frameModel().tabs[i].label)<=8);go(R::SortNext);}
        go(R::ChooseList);go(K::WifiBase);
        go(R::OpenBase+0);same("network detail");go(R::TabBase+1);same("network signal");
        go(R::Navigate);go(R::Find);go(R::KeyBase+34);same("keyboard");
        go(R::Navigate);
        go(R::Filter);same("wifi filter");assert(app.recon().page()==R::WifiFilter);
        go(R::Navigate);assert(app.recon().page()==R::Networks);      // The filter goes back to its list.
        go(R::ChooseList);go(K::BleBase);same("nearby: devices");assert(app.recon().page()==R::Devices);
        go(exitAction);
        assert(app.page()==K::Home && app.child()==K::None);          // NEARBY's back arrow leads home,
        go(K::BarNearby);assert(app.recon().page()==R::Devices);      // and NEARBY comes back to the list it was on.
        go(R::ChooseList);go(K::WifiBase);go(exitAction);
        go(K::OpenMenu);
        for(int i=2;i<5;++i){go(K::WifiBase+i);same("recon page");go(exitAction);}   // Instruments from the menu.
        go(K::BarHome);go(K::OpenMenu);same("menu");
        go(K::OpenNodes);same("connections");go(K::BarHome);
        go(K::BarAlerts);same("alerts");go(lookout::SectionApp::RowBase+0);same("alert detail");
        go(lookout::SectionApp::Navigate);go(exitAction);
        go(K::OpenMenu);go(K::MenuBase+0);same("status");go(exitAction);
        go(K::MenuBase+1);same("settings");go(exitAction);
        assert(app.page()==K::Menu && app.child()==K::None);
        lookout::DriveReport drive;
        drive.stage=lookout::DriveReport::Ready;drive.card=1;app.driveReport(drive);
        go(K::Navigate);go(K::BarDrive);same("drive ready");
        go(lookout::DriveApp::Primary);
        drive.stage=lookout::DriveReport::Writing;drive.fixed=drive.dated=true;drive.wifiRows=17;drive.bleRows=6;
        app.driveReport(drive);same("drive live");
        go(lookout::DriveApp::Primary);same("drive stop confirmation");go(lookout::DriveApp::No);
        go(K::BarHome);same("home, recording");
        assert(app.page()==K::Home && app.child()==K::None && app.recording());
        app.tick(62000);same("home, historical highs");
        OverviewScreen counters(app.overviewModel());const auto summarySize=navBarContent(size);
        const auto boxes=counters.layout(summarySize,app.theme().textScale);
        for(std::size_t i=0;i<app.overviewModel().countCount;++i)
            assert(static_cast<int>(std::strlen(app.overviewModel().counts[i].label))*6<=boxes.count[i].w-2*chrome(summarySize).gap);
        assert(!std::strcmp(app.overviewModel().counts[0].label,"HIGH") &&
               !std::strcmp(app.overviewModel().counts[1].label,"MED"));
        for(std::size_t i=0;i<app.overviewModel().moreCount;++i)
            assert(static_cast<int>(std::strlen(app.overviewModel().more[i].label))*6<=boxes.more[i].w-2*chrome(summarySize).gap);
        go(K::OldHighHistory);same("old high history");
        go(lookout::SectionApp::RowBase);same("history detail");
        go(lookout::SectionApp::ButtonA);same("history hunt");
    }
    {   // Home must render a competing HIGH banner independently of strip height.
        using D=lookout::DeviceTracker::Sighting;
        const lookout::recon::BleWatchEntry entries[]={
            {lookout::recon::noCompany,"","STRONG HIGH",lookout::recon::watchAlert,0xFC81},
            {lookout::recon::noCompany,"","WEAK HIGH",lookout::recon::watchAlert,0xFC82}};
        const lookout::recon::Watchlist watch{nullptr,0,entries,2};
        for(Size size:{Size{480,320},Size{320,480}}) {
            lookout::DeviceTracker devices;devices.watch(&watch);Input input;
            K app(input,size,{nullptr,nullptr,&devices.store(),&devices.pins(),&watch});
            D heard[2]{};
            for(unsigned i=0;i<2;++i){heard[i].address[0]=0x02;heard[i].address[5]=i+1;
                heard[i].company=lookout::recon::noCompany;heard[i].service=entries[i].service;}
            heard[0].signal=-60;heard[1].signal=-94;
            assert(devices.pass(heard,1,0));app.tick(2000);app.perform(K::DismissAlert);
            assert(devices.pass(heard,2,3000));app.tick(4000);assert(app.overviewModel().secondaryVisible && !app.bannerShown());
            const auto whole=draw(app,size,size.height);
            for(int height:{8,13,32})assert(whole==draw(app,size,height));
            ++pages;
        }
    }
    std::printf("strips: %d pages drawn identically at 8, 13 and 32 rows and as one strip\n",pages);
}
