// Writes Lookout's shell, with the bar along the bottom, in both orientations. Made-up networks.
#include "lookout_app.h"
#include "network_tracker.h"
#include "ppm_display.h"
#include <cstdio>
#include <memory>
#include <vector>
static bool save(lookout::LookoutApp& app,skateboard::Size size,const char* orientation,const char* name,
                 const skateboard::Theme* palette=nullptr) {
    char path[64];std::snprintf(path,sizeof path,"shell-%s-%s.ppm",orientation,name);
    PpmDisplay display(size);std::vector<uint16_t> strip(size.width*8);
    skateboard::Renderer renderer(strip.data(),strip.size());
    if(!renderer.begin(app,size,palette?skateboard::sized(*palette,size):app.theme(),8))return false;
    while(renderer.busy())if(renderer.step(display)==skateboard::Step::Retry)return false;
    return display.save(path);
}
int main() {
    using K=lookout::LookoutApp;namespace h=lookout::handheld;namespace recon=lookout::recon;using S=lookout::NetworkTracker::Sighting;
    static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"}};
    static const recon::Watchlist list{entries,1};
    const S heard[]={{{0x02,0,0x5E,0,0,1},"ALPHA",1,20,1,-41},{{0x02,0,0x5E,0,0,2},"BRAVO",6,20,1,-58},{{0x02,0,0x5E,0,0,3},"",36,80,1,-66},
                     {{0x0A,0x0B,0x0C,0,0,4},"CAM 4",11,20,1,-49},{{0x0A,0x0B,0x0C,0,0,5},"",149,80,1,-72}};
    for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
        auto tracker=std::make_unique<lookout::NetworkTracker>();
        tracker->watch(&list);
        if(!tracker->pass(heard,5,0))return 1;
        const char* o=size.width>size.height?"landscape":"portrait";
        skateboard::Input input;K app(input,size,{&tracker->store(),&tracker->pins(),nullptr,nullptr,&list});if(!app.valid())return 1;
        // Desk fixtures for the header's Fleet roster and selected-node detail.
        {
            skateboard::Input fleetInput;K fleet(fleetInput,size,{});
            K::Power power;power.nodes=2;power.nodesOn=true;power.battery=85;power.gps=1;power.fix=1;power.satellites=12;power.card=1;
            fleet.power(power);fleet.perform(K::DismissNodeJoins);fleet.perform(K::OpenNodes);
            if(!fleet.settings().nodes())fleet.perform(lookout::ConnectionsApp::ToggleNodes);
            lookout::NodeDiagnostics nodes[2]{};
            for(unsigned i=0;i<2;++i){auto& d=nodes[i];d.id[0]=2;d.id[1]=0xa1;d.id[2]=i+1;d.build=7-i;d.ageMs=1000+2000*i;}
            auto& d=nodes[0];d.uptimeSeconds=1440;d.detailed=true;d.askedChannels=d.appliedChannels=3;
            d.askedDwellMs=d.appliedDwellMs=110;d.held=4;d.heldMost=160;d.retries=2;d.sweeps=180;d.delivered=420;d.signal=-52;
            d.chipSaid=true;d.chipCelsius=47;                         // The first says how warm its chip is; the second, on older firmware, does not.
            fleet.nodeDiagnostics(nodes,2);fleet.ultraStatus({});
            if(!save(fleet,size,o,"fleet"))return 1;
            {   // Seven nodes, then sixteen: the grid, and more than one grid.
                lookout::NodeDiagnostics many[16]{};
                for(unsigned i=0;i<16;++i){auto& m=many[i];m.id[0]=2;m.id[1]=0xb0;m.id[2]=i+1;m.build=i%5==2?20:21;m.ageMs=1000*(i%4);m.signal=int8_t(-44-int(i*3));
                                           m.chipSaid=m.build>=21;m.chipCelsius=int8_t(41+int(i*7%13));}   // Build 21 says how warm its chip is; the ones before it do not.
                many[3].ageMs=40000;                                  // One gone quiet, to see its colour.
                fleet.nodeDiagnostics(many,12);if(!save(fleet,size,o,"fleet-12"))return 1;
                {   // A bridge on: BRIDGES is lit, as the switches are.
                    fleet.perform(lookout::ConnectionsApp::BridgeBiscuit);fleet.power(power);
                    if(!save(fleet,size,o,"fleet-bridge"))return 1;
                    fleet.perform(lookout::ConnectionsApp::BridgeOff);fleet.power(power);
                }
                {   // A loss to accept: the strip's seventh switch.
                    K::Power lost=power;lost.nodes=1;lost.nodesMissing=true;fleet.power(lost);
                    if(!save(fleet,size,o,"fleet-loss"))return 1;
                    fleet.power(power);
                }
                fleet.nodeDiagnostics(many,16);if(!save(fleet,size,o,"fleet-16"))return 1;
                fleet.nodeDiagnostics(nodes,2);
            }
            fleet.perform(lookout::ConnectionsApp::NodeBase|0x02a101);
            auto& ch=fleet.fleetChannelSnapshot();ch.scanTotals(10,{60,4,156});ch.scanTotals(100,{60,31,42});ch.scanTotals(149,{60,8,117});
            fleet.nodeDiagnostics(nodes,2);
            if(!save(fleet,size,o,"fleet-node"))return 1;
        }
        if(!save(app,size,o,"home-clear"))return 1;
        app.power({64,false,false,1});app.tick(2000);
        if(!save(app,size,o,"home-notice"))return 1;
        app.perform(K::DismissAlert);if(!save(app,size,o,"home"))return 1;
        // Charging: the bolt through a low battery and a nearly full one.
        app.power({12,true,true,1});app.tick(2100);if(!save(app,size,o,"home-charging-low"))return 1;
        app.power({88,true,true,1});app.tick(2200);if(!save(app,size,o,"home-charging"))return 1;
        app.power({64,false,false,1});app.tick(2300);
        lookout::DriveReport drive;
        drive.stage=lookout::DriveReport::Ready;drive.card=1;drive.fixed=drive.dated=true;
        app.channelSource([](void*,uint8_t ch,uint16_t& rate,int8_t& signal){
            rate=uint16_t(8+(unsigned(ch)*19)%73);signal=-55;return ch!=14;
        },nullptr);
        app.driveReport(drive);app.perform(K::BarDrive);
        if(!save(app,size,o,"drive-ready"))return 1;
        app.perform(lookout::DriveApp::Primary);
        drive.stage=lookout::DriveReport::Writing;drive.bridge=2;drive.elapsed=768;drive.metres=8500;drive.wifiRows=1248;drive.bleRows=216;
        app.driveReport(drive);
        if(!save(app,size,o,"drive-live"))return 1;
        app.perform(K::BarHome);if(!save(app,size,o,"home-recording"))return 1;
        {   // The same with the phone bridge on and a phone being sent to.
            auto v=app.settings().values();v.bridge=true;app.loadSettings(v);
            K::Power p{64,false,false,1};p.bridge=3;app.power(p);app.tick(2400);
            app.perform(K::DismissAlert);
            if(!save(app,size,o,"home-phone"))return 1;
            v.bridge=false;app.loadSettings(v);app.power({64,false,false,1});app.tick(2500);app.perform(K::DismissAlert);
        }
        app.perform(K::BarDrive);app.perform(lookout::DriveApp::Primary);
        if(!save(app,size,o,"drive-stop"))return 1;
        app.perform(lookout::DriveApp::Yes);
        drive.stage=lookout::DriveReport::Saved;drive.csv=23;drive.track=38;drive.uploadable=true;
        app.driveReport(drive);
        if(!save(app,size,o,"drive-saved"))return 1;
        app.perform(K::BarAlerts);if(!save(app,size,o,"alerts"))return 1;
        app.perform(K::BarNearby);if(!save(app,size,o,"nearby"))return 1;
        app.perform(K::BarHome);app.perform(K::OpenMenu);if(!save(app,size,o,"menu"))return 1;
        app.perform(K::WifiBase+2);app.perform(lookout::ReconApp::ViewFrames);
        if(!save(app,size,o,"channels-frames"))return 1;
        app.perform(lookout::ReconApp::TabBase+1);
        if(!save(app,size,o,"channels-5ghz"))return 1;
        app.perform(lookout::ReconApp::ViewWaterfall);
        constexpr uint8_t bands[]={1,6,11,36,44,52,60};
        std::array<S,32> samples{};
        for(unsigned row=0;row<16;++row) {
            for(unsigned i=0;i<samples.size();++i) {
                auto& sample=samples[i];
                sample={{0x02,0,0,1,0,uint8_t(i)},"",bands[(i/(2+row%5)+row/4)%7],20,1,-60};
            }
            const unsigned now=4000+row*2000;
            if(!tracker->pass(samples.data(),samples.size(),now))return 1;
            app.tick(now);
        }
        if(!save(app,size,o,"waterfall-5ghz"))return 1;
        app.perform(lookout::ReconApp::TabBase);
        if(!save(app,size,o,"waterfall-2ghz"))return 1;
        app.perform(skateboard::exitAction);
        app.perform(K::MenuBase+1);if(!save(app,size,o,"settings"))return 1;
        {   // FILES, a saved drive: read from an older drive's files, and one with its own summary.
            using F=lookout::FilesApp;
            lookout::LookoutApp files(input,size,{});files.files().enableFolders();
            files.perform(K::OpenMenu);files.perform(K::MenuBase+2);files.files().openRecordings();
            const F::Entry drives[]={{"Drive 012",0,false,0,true},{"Drive 011",0,false,0,true}};
            files.filesList(drives,2,2,0,true);files.perform(F::RowBase+1);
            F::DriveFacts facts;facts.state=F::DriveFacts::Ready;
            std::snprintf(facts.summary.started,sizeof facts.summary.started,"2026-12-15 21:57");
            facts.summary.seconds=316;facts.summary.metres=1380;facts.summary.networks=2218;facts.summary.devices=2805;
            files.filesDrive(facts);if(!save(files,size,o,"saved-drive-older"))return 1;
            facts.summary.recorded=true;facts.summary.alerts=2;
            files.filesDrive(facts);if(!save(files,size,o,"saved-drive"))return 1;
            facts.summary.cardErrors=13;facts.summary.cardRestarts=1;
            files.filesDrive(facts);if(!save(files,size,o,"saved-drive-recovered"))return 1;
            // Its TRACK: a made-up way round some blocks, with a stretch not known, and made-up things on a made-up list.
            const lookout::recon::WatchEntry makers[]={{{0x02,0x00,0x5e},"TEST CAMERA",24,lookout::recon::watchAlert},{{0x02,0x00,0x5f},"TEST ROUTER",24,lookout::recon::watchWarn}};
            lookout::recon::Watchlist madeUp;madeUp.entries=makers;madeUp.count=2;
            const uint8_t kinds[]={lookout::family::DashCam,lookout::family::Vehicle},families[]={lookout::family::Cameras,lookout::family::Vehicles};
            lookout::LookoutFeeds feeds;feeds.watchlist=&madeUp;feeds.families=families;feeds.familyCount=2;feeds.kinds=kinds;
            lookout::LookoutApp track(input,size,feeds);track.files().enableFolders();
            track.perform(K::OpenMenu);track.perform(K::MenuBase+2);track.files().openRecordings();
            track.filesList(drives,2,2,0,true);track.perform(F::RowBase+1);
            static lookout::drives::Route way;way.clear();
            const double corners[][2]={{0,0},{300,0},{300,180},{520,180},{560,260},{560,620},{330,620},{330,420},{120,420},{120,130},{20,130}};
            double n=0,x=0;way.point(10,20,false);
            for(const auto& to:corners)while(std::abs(to[0]-n)+std::abs(to[1]-x)>6) {
                const double far=std::hypot(to[0]-n,to[1]-x);n+=(to[0]-n)*6/far;x+=(to[1]-x)*6/far;
                if(to[1]==620 && n<500 && n>380)continue;
                way.point(10+n/111320,20+x/109630,to[1]==620 && n<=380 && n>373);
            }
            auto heard=[&](uint8_t last,uint8_t maker,const char* name,double north,double east,int dbm,const char* when) {
                const uint8_t a[6]={2,0,maker,0,0,last};const lookout::drives::Heard h{a,last%2==0,name,lookout::recon::noCompany};
                way.heard(h,lookout::drives::toldBy(madeUp,h),10+north/111320,20+east/109630,dbm,when);};
            heard(1,0x5e,"TEST-DASH-01",300,90,-57,"21:58:10");heard(2,0x5e,"",306,96,-71,"21:58:12");heard(3,0x5f,"TEST BUS WIFI",540,250,-66,"21:59:40");heard(4,0x5e,"CAM",335,500,-48,"22:01:02");
            facts.route=&way;facts.whole=true;track.filesDrive(facts);track.perform(F::ButtonB);if(!save(track,size,o,"saved-drive-track"))return 1;
            track.perform(F::Primary);if(!save(track,size,o,"saved-drive-marks"))return 1;
            track.perform(F::RowBase);if(!save(track,size,o,"saved-drive-mark"))return 1;
            way.clear();facts.state=F::DriveFacts::Reading;facts.percent=12;facts.whole=false;track.perform(F::Navigate);
            track.filesDrive(facts);if(!save(track,size,o,"saved-drive-track-reading"))return 1;
        }
    }
    std::puts("Wrote shell-*.ppm");
}
