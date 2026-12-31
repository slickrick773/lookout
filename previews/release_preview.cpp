// Writes the screens for a release page: the product's own pages, drawn at the desk from a walk
// made up here. The watch list is the one the firmware ships, so the labels read as they do on a
// board. Every network, device, address tail, signal and place below is invented: nothing was
// heard, and no board was asked. ABOUT is left out, since it shows a board's own addresses.
#include "ble_watchlist.h"
#include "name_watchlist.h"
#include "device_tracker.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include "skateboard/core/client_link.h"
#include "../firmware/ws_c5_35/src/watchlist_data.h"
#include "ppm_display.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <vector>
namespace {
using K=lookout::LookoutApp;using S=lookout::SectionApp;
namespace recon=lookout::recon;
std::mt19937 dice(20261218);
int roll(int span) {return int(dice()%uint32_t(span));}

// The list as firmware/ws_c5_35/src/main.cpp hands it over: the makers' address blocks, the
// Bluetooth signs, the names; with each entry's family and what its maker makes.
constexpr std::size_t makers=sizeof lookout::watchdata::entries/sizeof lookout::watchdata::entries[0];
constexpr std::size_t listed=makers+lookout::bleWatchShipped+lookout::nameWatchShipped;
const recon::Watchlist shipped{lookout::watchdata::entries,makers,lookout::bleWatchShippedEntries,lookout::bleWatchShipped,
                               lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
uint8_t families[listed],kinds[listed];
lookout::LookoutFeeds listFeeds() {
    std::size_t at=0;
    for(std::size_t i=0;i<makers;++i){kinds[at]=lookout::watchdata::kinds[i];families[at++]=lookout::watchdata::families[i];}
    for(std::size_t i=0;i<lookout::bleWatchShipped;++i)families[at++]=lookout::family::ofLabel(lookout::bleWatchShippedEntries[i].label);
    for(std::size_t i=0;i<lookout::nameWatchShipped;++i)families[at++]=lookout::family::ofLabel(lookout::nameWatchShippedEntries[i].label);
    lookout::LookoutFeeds feeds;feeds.watchlist=&shipped;feeds.families=families;feeds.familyCount=at;feeds.kinds=kinds;
    return feeds;
}

bool save(K& app,skateboard::Size size,const char* name) {
    char path[64];std::snprintf(path,sizeof path,"release-%s-%s.ppm",size.width>size.height?"landscape":"portrait",name);
    PpmDisplay display(size);std::vector<uint16_t> strip(std::size_t(size.width)*8);
    skateboard::Renderer renderer(strip.data(),strip.size());
    app.beginFrame();                                    // As the run loop does before each frame.
    // RADAR settles its names when a whole frame is about to be drawn, which here every frame is: say so as
    // anything done on the page does, and let it settle them.
    if(app.radarOpen()){app.perform(0);(void)app.refreshed();}
    bool drawn=renderer.begin(app,size,app.theme(),8);
    while(drawn && renderer.busy())drawn=renderer.step(display)!=skateboard::Step::Retry;
    app.endFrame();
    return drawn && display.save(path);
}

// The film (`release-preview film`): the same walk upright, each picture kept for a time, and FIND's turn,
// RADAR's turn and SPECTRUM's sweeps as they go, six times faster than they went. film.txt lists the
// frames and how long each stays, for ffmpeg (tools/release_pictures.sh).
struct Reel {bool on=false;int count=0;std::FILE* list=nullptr;} reel;
bool frame(K& app,skateboard::Size size,double seconds) {
    if(!reel.on)return true;
    char name[16];std::snprintf(name,sizeof name,"film-%04d",reel.count++);
    if(!save(app,size,name))return false;
    std::fprintf(reel.list,"file 'release-portrait-%s.ppm'\nduration %.4f\n",name,seconds);
    return true;
}

// What is on the air along the made-up walk, and from when to when (seconds from the start).
struct Network {const char* name;uint8_t channel,width,security;int level;int from,to;uint8_t address[6];int rise;};
struct Device {const char* name;uint16_t company,makerData,service;int level;int from,to;uint8_t address[6];};
constexpr int walk=840;                                  // Fourteen minutes: long enough for a tag to have stayed ten.
constexpr const char* names[]={"HOME-5G","HOME-2G","MAPLE HOUSE","BLUE DOOR","CORNER CAFE","","PRINTER-4F","GARAGE","UPSTAIRS","STUDIO B",
    "LAUNDROMAT","BOOKSHOP","APT 3B","APT 4A","ROOFTOP","WORKSHOP","BASEMENT","","FRONT DESK","PIZZA GUEST","THE ANNEX","NUMBER 12",
    "NUMBER 14","GREENHOUSE","OLD MILL","BARBER","BAKERY","BAKERY GUEST","LOFT","","DOWNSTAIRS","PORCH","FIELD OFFICE","TREEHOUSE","SALON","GUEST"};
constexpr uint8_t channels[]={6,1,11,36,6,1,11,149,6,44,1,6,11,157,36,6,1,11,48,6,153,1,11,6,40,1,6,161,11,6,1,44,36,11,6,149};
// The rest of the street, further off: a network or two on most channels, more where the routers' own choice
// falls (1, 6, 11; 36 to 48 and 149 to 161), a few on the channels in between and on the ones radar shares.
constexpr uint8_t street[]={1,1,1,1,1,1,2,3,3,4,5,6,6,6,6,6,6,6,6,7,8,8,9,9,10,11,11,11,11,11,11,
    36,36,36,40,40,44,44,44,44,48,48,52,56,60,64,100,100,104,108,112,116,132,136,149,149,149,149,149,153,153,157,157,157,157,161,161,161,165};
constexpr const char* gadgets[]={"","TV LIVING RM","","SOUNDBAR","","","BIKE LIGHT","","WATCH 7F2","","EARBUDS","","","SCALE","","THERMOSTAT"};
constexpr uint16_t firms[]={0x004C,0x0006,0x004C,recon::noCompany,0x0075,0x004C,0x00E0,recon::noCompany};
constexpr const char* asked[]={"HOME-5G","","GUEST","","APT 3B","BOOKSHOP","","CORNER CAFE"};

class Walk {
public:
    explicit Walk(skateboard::Size size):size_(size) {
        for(std::size_t i=0;i<std::size(names);++i) {
            Network n{names[i],channels[i],uint8_t(channels[i]>14?80:20),uint8_t(i%9==4?0:i%7==3?2:1),-47-int(i*17%40),
                      i<12?0:int(i-12)*30,0,{0x02,0x00,0x5E,0x00,0x00,uint8_t(i+1)},0};
            n.to=n.from+330+int(i*53%420);
            networks_.push_back(n);
        }
        for(std::size_t i=0;i<std::size(street);++i) {
            const std::size_t k=(i*11)%std::size(street);              // Not in the order of their channels.
            Network n{k%4==1?"":names[(k*7+3)%std::size(names)],street[k],uint8_t(street[k]>14?80:20),uint8_t(k%8==5?0:k%5==2?2:1),-70-int(k*13%24),
                      i%4?0:int(i*41%360),0,{0x02,0x00,0x5E,0x10,0x00,uint8_t(k+1)},0};
            n.to=n.from+520+int(i*67%320);
            networks_.push_back(n);
        }
        // A plate reader walked up to, and a body camera that passed some minutes ago. Their makers' registered
        // blocks, as the list needs for a match, with tails made up here.
        networks_.push_back({"",6,20,1,-86,640,walk,{0xB4,0x1E,0x52,0x00,0x5E,0x01},34});
        networks_.push_back({"",11,20,1,-71,520,584,{0x00,0x25,0xDF,0x00,0x5E,0x02},0});
        for(int i=0;i<64;++i) {
            Device d{gadgets[i%std::size(gadgets)],firms[i%std::size(firms)],uint16_t(i%3?0x1005:0x1007),0,-48-(i*23)%44,
                     i<20?0:(i-20)*18,0,{0x42,0x00,0x5E,0x01,0x00,uint8_t(i+1)}};
            d.to=d.from+200+(i*71)%460;
            devices_.push_back(d);
        }
        // A tag that has come along since the second minute, glasses by their name, a drone saying who it
        // is, and a second tag not yet near long enough to count.
        devices_.push_back({"",0x004C,recon::bleFindMy(recon::FindMy::AirTag),0,-63,100,walk,{0x42,0x00,0x5E,0x02,0x00,0x01}});
        devices_.push_back({"Ray-Ban Meta",recon::noCompany,0xFFFF,0,-72,770,walk,{0x42,0x00,0x5E,0x02,0x00,0x02}});
        devices_.push_back({"",recon::noCompany,0xFFFF,0xFFFA,-66,790,walk,{0x42,0x00,0x5E,0x02,0x00,0x03}});
        devices_.push_back({"",recon::noCompany,0xFFFF,0xFEED,-79,650,walk,{0x42,0x00,0x5E,0x02,0x00,0x04}});

        auto feeds=listFeeds();
        wifi_->watch(&shipped);ble_->watch(&shipped);probes_->watch(&shipped);
        wifi_->alertAgainAfter(2);ble_->alertAgainAfter(2);probes_->alertAgainAfter(2);
        feeds.networks=&wifi_->store();feeds.networkPins=&wifi_->pins();feeds.devices=&ble_->store();feeds.devicePins=&ble_->pins();
        feeds.probes=&probes_->store();feeds.clients=&clients_->store();feeds.air=air_.get();air_->twinRoom(twins_.get());
        app_=std::make_unique<K>(input_,size,feeds);
        radar_=std::make_unique<lookout::Radar>();app_->radarRoom(radar_.get());
        app_->spectrumRoom(room_.get());
        lookout::DriveReport drive;drive.stage=lookout::DriveReport::Ready;drive.card=1;drive.fixed=drive.dated=true;
        app_->driveReport(drive);
    }
    bool valid() const {return app_->valid();}
    K& app() {return *app_;}
    uint32_t now() const {return ms_;}
    // The scans' passes and the page's clock, up to `until`. `each` is called every 50 ms, for what
    // moves faster than a scan pass.
    template<class Each> bool run(uint32_t until,Each each) {
        while(ms_<until) {
            ms_+=50;
            if(ms_%2000==0 && !wifiPass())return false;
            if(ms_%2000==0)airPass();
            if(ms_%2000==900 && !blePass())return false;
            each(ms_);
            if(ms_%500==0)app_->tick(ms_);
            if(moving_ && ms_%500==0){quiet();if(!frame(*app_,size_,1.0/12))return false;}
        }
        return true;
    }
    bool run(uint32_t until) {return run(until,[](uint32_t){});}
    bool shot(const char* name) {return save(*app_,size_,name);}
    bool hold(double seconds) {return frame(*app_,size_,seconds);}
    void moving(bool on) {moving_=reel.on && on;}
    // A notice under the header belongs to the page it was raised on; the pictures after HOME go without.
    void quiet() {while(app_->alertShowing())app_->perform(K::DismissAlert);}

    // RADAR: eight seconds standing still, the plate reader and forty other things about. No chance in it, so
    // the pictures drawn after it stay as they were. In the film, a frame for each time the page draws itself.
    bool around() {
        const uint32_t from=ms_;
        const uint8_t reader[6]={0xB4,0x1E,0x52,0x00,0x5E,0x01};
        constexpr const char* worn[]={"","Tile","","JBL Flip 6","","APPLE","","Galaxy Watch","","SAMSUNG","","GOOGLE"};
        while(ms_<from+8000) {
            ms_+=50;
            for(uint8_t d=0;d<41;++d)if((ms_/50+d*3u)%7==0) {
                uint8_t a[6]={0x02,uint8_t(d*37),0x5E,uint8_t(d*11),0x00,uint8_t(10+d)};
                if(!d)std::memcpy(a,reader,6);
                const bool bluetooth=d%3==1;
                app_->radarHeard(a,bluetooth,int8_t(-50-(d*29%26)+int(ms_/50+d)%3),ms_,bluetooth?worn[d%12]:d%5==2?"":names[d%36],bluetooth?0:channels[d%36]);
            }
            if(ms_%150)continue;
            app_->tick(ms_);
            if(moving_){quiet();if(!frame(*app_,size_,0.15))return false;}
        }
        return true;
    }
    // FIND: one slow turn on the spot and a few seconds facing where it began. The body shades what is
    // behind, as tests/direction_test.cpp has it; the reader stands a little to the right of where the turn began.
    bool turn() {
        constexpr double source=22,shade=12;
        const uint32_t from=ms_;
        app_->turnThere(true);
        std::normal_distribution<double> fade(0,1.2);
        return run(from+41000,[&](uint32_t ms) {
            const double way=std::min(360.0,double(ms-from)/100.0);
            app_->turned(float(way),ms);
            if(ms%100)return;
            double off=std::fmod(std::abs(way-source),360.0);if(off>180)off=360-off;off/=57.29578;
            const double level=-54-shade*(off>1.2?std::min(1.0,off-1.2):0)+fade(dice);
            app_->huntSignal(int8_t(std::lround(level)),ms);
        });
    }

    // SPECTRUM: sweeps of 2.4 GHz made up here, as a street's worth of air looks rather than a diagram of it.
    // Several networks to a channel, near and far, so each channel's top stands at more than one height; two
    // networks off the 1, 6, 11 grid, lapping their neighbours; each network flat across its 16 MHz with the
    // hollow at its centre and uneven with the echoes of a room, not a dome; one old slow beacon, which is a
    // dome; Bluetooth hopping, its three advertising channels busiest; two narrow Zigbee channels. Each burst
    // is a glimpse, so a network shows in some sweeps and not in others.
    // Before the first sweep: the steps of a board whose radio is tuned to Wi-Fi channels alone. None: the band's own.
    void sweepPlan(lookout::spectrum::Plan plan) {sweepPlan_=plan;}
    void sweep(int sweeps) {
        using namespace lookout::spectrum;
        // One sweep kept from call to call: the page takes a new one as the band having been changed.
        if(!taking_){taking_=std::make_unique<Sweep>(0);transform_=std::make_unique<Transform>();taking_->plan(sweepPlan_);}
        auto& taking=taking_;auto& transform=transform_;
        std::normal_distribution<double> hiss(0,1.5);std::uniform_real_distribution<double> part(0,1);
        struct Tone {double mhz,size,phase;};
        constexpr struct {double mhz,size,share;bool slow;} wifi[]={
            {2437,20,0.62,false},{2437,10,0.14,false},{2437,4.5,0.12,false},      // 6: one near and busy, two further off.
            {2412,13,0.24,false},{2412,5.5,0.20,false},{2412,7,0.10,true},        // 1, with an old slow beacon.
            {2462,9,0.20,false},{2462,4,0.18,false},                              // 11.
            {2422,4.2,0.11,false},{2452,6.5,0.13,false}};                         // 3 and 9: somebody's own choice.
        for(int done=0;done<sweeps;) {
            std::vector<Tone> tones;
            double busy[4]{};int taken=0;                         // One network at a time where they can hear each other.
            for(const auto& w:wifi) {
                if(part(dice)>=w.share)continue;
                bool waits=false;for(int i=0;i<taken;++i)waits=waits || std::abs(busy[i]-w.mhz)<12;
                if(waits || taken==4)continue;
                busy[taken++]=w.mhz;
                const double loud=w.size*(0.75+0.5*part(dice)),echo=0.12+0.1*part(dice),turn=part(dice)*6.2832,deep=0.15+0.3*part(dice);
                if(w.slow) {                                          // 11 MHz of chips: a dome, with its small side lobes.
                    for(double f=w.mhz-16;f<w.mhz+16;f+=0.3125) {
                        const double x=3.14159265*(f-w.mhz)/11.0,lobe=std::abs(x)<1e-6?1.0:std::abs(std::sin(x)/x);
                        if(lobe>0.04)tones.push_back({f,loud*lobe*(0.8+0.4*part(dice)),part(dice)*6.2832});
                    }
                    continue;
                }
                for(double f=w.mhz-8.125;f<w.mhz+8.2;f+=0.3125) {  // 52 carriers, none at the centre.
                    if(std::abs(f-w.mhz)<0.2)continue;
                    const double room=1.0+deep*std::cos(6.2832*echo*(f-w.mhz)+turn);
                    tones.push_back({f,loud*room*(0.7+0.6*part(dice)),part(dice)*6.2832});
                }
                for(double f=8.6;f<13;f+=0.45) {                     // What spills past its edges, far below its top.
                    const double spill=loud*0.07*(1.0-(f-8.6)/6.0);
                    tones.push_back({w.mhz-f,spill,part(dice)*6.2832});tones.push_back({w.mhz+f,spill,part(dice)*6.2832});
                }
            }
            for(int hop=0;hop<2;++hop)if(part(dice)<0.34){const double f=2402+roll(79),loud=9+22*part(dice);for(double d=-0.3;d<0.4;d+=0.3)tones.push_back({f+d,loud,part(dice)*6.2832});}
            if(part(dice)<0.2){const double f=roll(3)==0?2402:roll(2)?2426:2480,loud=14+22*part(dice);for(double d=-0.4;d<0.5;d+=0.4)tones.push_back({f+d,loud,part(dice)*6.2832});}
            if(part(dice)<0.07){const double f=roll(2)?2425:2475;for(double d=-0.9;d<1.0;d+=0.3)tones.push_back({f+d,7*(1.0-std::abs(d)*0.5),part(dice)*6.2832});}
            const double center=taking->centerMHz();
            const bool clipped=transform->run([&](std::size_t i,int& re,int& im) {
                std::complex<double> s{hiss(dice)+14,hiss(dice)-9};      // A little noise, and the receiver's own leak.
                for(const Tone& t:tones)if(std::abs(t.mhz-center)<10)s+=std::polar(t.size,6.2832*(t.mhz-center)/sampleMHz*double(i)+t.phase);
                re=std::clamp(int(std::lround(s.real())),-512,511);im=std::clamp(int(std::lround(s.imag())),-512,511);
            });
            taking->add(*transform,clipped);
            if(++bursts_%3)continue;
            if(taking->next()){app_->spectrum().row(*taking);++done;}
        }
    }
    void power() {
        K::Power p;p.battery=78;p.card=1;p.gps=true;p.fix=1;p.satellites=11;p.inView=14;p.gpsDated=true;p.memoryFreeKb=212;
        p.wifiPasses=ms_/2000;p.blePasses=ms_/2000;p.saved=wifi_->saved()+ble_->saved();
        app_->power(p,ms_);
    }
private:
    // Told from the air itself, in the walk's last minute: a Pwnagotchi's beacon, and then an open network
    // wearing a locked one's name. Both made up here, as everything else on the walk is.
    void airPass() {
        const int second=int(ms_/1000);
        if(second>=walk-44) {
            uint8_t beacon[36]={0x80};
            for(int i=0;i<6;++i){beacon[4+i]=0xFF;beacon[10+i]=lookout::airalert::pwnagotchiSender[i];beacon[16+i]=uint8_t(0x02+i);}
            air_->frame(beacon,sizeof beacon,int8_t(-58-int(ms_/2000%3)),6,ms_);
        }
        if(second>=walk-20) {
            static const uint8_t open[6]={0x02,0x00,0x5E,0x20,0x00,0x01},locked[6]={0x06,0x00,0x5E,0x20,0x00,0x02};
            const lookout::airalert::Net pair[]={{"HARBOR CAFE",open,true},{"HARBOR CAFE",locked,false}};
            const int8_t signals[]={int8_t(-49-int(ms_/2000%2)),-67};const uint8_t channels[]={11,11};
            air_->networks(pair,2,signals,channels,ms_);
        }
    }
    bool wifiPass() {
        const int second=int(ms_/1000);
        std::vector<lookout::NetworkTracker::Sighting> heard;
        for(const auto& n:networks_) {
            if(second<n.from || second>n.to || roll(10)==0)continue;
            const int nearer=n.rise?n.rise*(second-n.from)/(n.to-n.from):0;
            lookout::NetworkTracker::Sighting s{{},n.name,n.channel,n.width,n.security,int8_t(n.level+nearer+roll(5)-2)};
            std::memcpy(s.bssid,n.address,6);heard.push_back(s);
        }
        std::vector<lookout::ProbeTracker::Sighting> asking,joined;
        char network[8][13];
        for(int i=0;i<8;++i) {
            if((second/40+i)%4==0)continue;                  // They come and go.
            lookout::ProbeTracker::Sighting s{{0x02,0x00,0x5E,0x03,0x00,uint8_t(i+1+second/300)},asked[i],i%2==0,recon::noCompany,int8_t(-58-i*4+roll(5))};
            asking.push_back(s);
        }
        for(int i=0;i<8;++i) {
            if((second/60+i)%5==0)continue;
            skateboard::core::clientNetworkName(network[i],networks_[std::size_t(i)].address);
            skateboard::core::ClientTracker::Sighting s{{0x02,0x00,0x5E,0x04,0x00,uint8_t(i+1+second/240)},network[i],false,recon::noCompany,int8_t(-55-i*3+roll(5))};
            s.service=networks_[std::size_t(i)].channel;joined.push_back(s);
        }
        if(!wifi_->pass(heard.data(),heard.size(),ms_) || !probes_->pass(asking.data(),asking.size(),ms_) || !clients_->pass(joined.data(),joined.size(),ms_))return false;
        app_->wifiPass(ms_,0);power();
        return true;
    }
    bool blePass() {
        const int second=int(ms_/1000);
        std::vector<lookout::DeviceTracker::Sighting> heard;
        for(const auto& d:devices_) {
            if(second<d.from || second>d.to || roll(8)==0)continue;
            lookout::DeviceTracker::Sighting s{{},d.name,true,d.company,int8_t(d.level+roll(5)-2),d.service,d.makerData};
            std::memcpy(s.address,d.address,6);heard.push_back(s);
        }
        return ble_->pass(heard.data(),heard.size(),ms_);
    }
    skateboard::Size size_;skateboard::Input input_;
    std::vector<Network> networks_;std::vector<Device> devices_;
    std::unique_ptr<lookout::NetworkTracker> wifi_=std::make_unique<lookout::NetworkTracker>();
    std::unique_ptr<lookout::DeviceTracker> ble_=std::make_unique<lookout::DeviceTracker>();
    std::unique_ptr<lookout::ProbeTracker> probes_=std::make_unique<lookout::ProbeTracker>();
    std::unique_ptr<skateboard::core::ClientTracker> clients_=std::make_unique<skateboard::core::ClientTracker>();
    std::unique_ptr<lookout::SpectrumRoom> room_=std::make_unique<lookout::SpectrumRoom>();
    std::unique_ptr<lookout::airalert::Findings> air_=std::make_unique<lookout::airalert::Findings>();
    std::unique_ptr<lookout::airalert::TwinWatch::Room> twins_=std::make_unique<lookout::airalert::TwinWatch::Room>();
    bool moving_=false;std::unique_ptr<lookout::Radar> radar_;
    lookout::spectrum::Plan sweepPlan_{};
    std::unique_ptr<lookout::spectrum::Sweep> taking_;std::unique_ptr<lookout::spectrum::Transform> transform_;std::unique_ptr<K> app_;
    uint32_t ms_=0;unsigned bursts_=0;
};

// The row of a list that reads `label`, as an action; zero when it is not on the page.
skateboard::Action rowOf(const skateboard::ListModel& list,const char* label) {
    for(std::size_t i=0;i<list.count && i<S::maxRows;++i)
        if(list.rows[i].label && !std::strcmp(list.rows[i].label,label))return S::RowBase+static_cast<skateboard::Action>(i);
    return 0;
}

// A saved drive's TRACK: the made-up way round some blocks that previews/shell_preview.cpp draws, with a
// stretch not known, and things on the shipped list heard along it.
bool savedDrive(skateboard::Size size) {
    using F=lookout::FilesApp;
    skateboard::Input input;auto files=std::make_unique<K>(input,size,listFeeds());
    K::Power p;p.battery=78;p.card=1;p.gps=true;p.fix=1;p.satellites=11;p.inView=14;p.wifiPasses=p.blePasses=1;files->power(p,0);
    files->files().enableFolders();
    files->perform(K::OpenMenu);files->perform(K::MenuBase+2);files->files().openRecordings();
    const F::Entry drives[]={{"Drive 012",0,false,0,true},{"Drive 011",0,false,0,true}};
    files->filesList(drives,2,2,0,true);files->perform(F::RowBase+1);
    F::DriveFacts facts;facts.state=F::DriveFacts::Ready;
    std::snprintf(facts.summary.started,sizeof facts.summary.started,"2026-12-15 21:57");
    facts.summary.seconds=316;facts.summary.metres=1380;facts.summary.networks=2218;facts.summary.devices=2805;
    facts.summary.recorded=true;facts.summary.alerts=4;
    files->filesDrive(facts);if(!save(*files,size,"saved-drive"))return false;
    static lookout::drives::Route way;way.clear();
    const double corners[][2]={{0,0},{300,0},{300,180},{520,180},{560,260},{560,620},{330,620},{330,420},{120,420},{120,130},{20,130}};
    double n=0,x=0;way.point(10,20,false);
    for(const auto& to:corners)while(std::abs(to[0]-n)+std::abs(to[1]-x)>6) {
        const double far=std::hypot(to[0]-n,to[1]-x);n+=(to[0]-n)*6/far;x+=(to[1]-x)*6/far;
        if(to[1]==620 && n<500 && n>380)continue;
        way.point(10+n/111320,20+x/109630,to[1]==620 && n<=380 && n>373);
    }
    const auto heard=[&](const uint8_t a[6],bool bluetooth,const char* name,double north,double east,int dbm,const char* when) {
        const lookout::drives::Heard h{a,bluetooth,name,recon::noCompany};
        way.heard(h,lookout::drives::toldBy(shipped,h),10+north/111320,20+east/109630,dbm,when);};
    const uint8_t reader[6]={0xB4,0x1E,0x52,0x00,0x5E,0x01},second[6]={0xB4,0x1E,0x52,0x00,0x5E,0x03},dash[6]={0x02,0x00,0x5E,0x05,0x00,0x01},glasses[6]={0x42,0x00,0x5E,0x05,0x00,0x02};
    heard(reader,false,"",300,90,-57,"21:58:10");heard(second,false,"",306,96,-71,"21:58:12");
    heard(glasses,true,"Ray-Ban Meta",540,250,-66,"21:59:40");heard(dash,false,"DashCam-0412",335,500,-48,"22:01:02");
    facts.route=&way;facts.whole=true;files->filesDrive(facts);files->perform(F::ButtonB);
    return save(*files,size,"saved-drive-track") && frame(*files,size,3.5);
}
}

int main(int count,char** words) {
    reel.on=count>1 && !std::strcmp(words[1],"film");
    if(reel.on && !(reel.list=std::fopen("film.txt","w")))return 1;
    for(const auto size:{skateboard::Size{320,480},skateboard::Size{480,320}}) {
        const bool upright=size.height>size.width;
        if(reel.on && !upright)break;
        auto made=std::make_unique<Walk>(size);Walk& w=*made;K& app=w.app();
        if(!w.valid())return 1;
        // The walk, and three seconds on: what was heard last was heard a moment ago, as on a board.
        if(!w.run(walk*1000+3000))return 1;
        if(!w.shot("home") || !w.hold(3))return 1;
        w.quiet();
        app.perform(K::BarAlerts);if(!w.run(w.now()+500) || !w.shot("alerts") || !w.hold(2.5))return 1;
        if(!upright)continue;                               // On its side: the landing page and the list.

        // One alert's own page, then FIND on it with a turn made.
        const auto reader=rowOf(app.alerts().listModel(),"FLOCK SAFETY");
        if(!reader)return 1;
        app.perform(reader);if(!w.run(w.now()+1000) || !w.shot("alert") || !w.hold(3))return 1;
        app.perform(S::ButtonA);
        w.moving(true);
        if(!w.turn() || !app.direction().result().known)return 1;
        w.moving(false);
        w.quiet();if(!w.shot("find") || !w.hold(2))return 1;
        app.perform(K::BarHome);app.perform(K::OpenMenu);
        if(!w.shot("menu") || !w.hold(1.5))return 1;
        app.perform(K::MenuBase+5);
        w.moving(true);
        if(!app.radarOpen() || !w.around())return 1;
        w.moving(false);
        w.quiet();if(!w.shot("radar") || !w.hold(2.5))return 1;

        app.perform(K::BarHome);app.perform(K::OpenMenu);
        app.perform(K::MenuBase+3);if(!app.spectrumOpen())return 1;
        for(int part=0;part<40;++part) {                    // 120 sweeps; in the film, a frame every three.
            w.sweep(3);
            if(reel.on && (!w.run(w.now()+500) || !w.hold(0.1)))return 1;
        }
        if(!w.run(w.now()+500))return 1;
        w.quiet();if(!w.shot("spectrum") || !w.hold(1.5))return 1;

        app.perform(K::BarNearby);if(!w.run(w.now()+2000))return 1;
        w.quiet();if(!w.shot("nearby") || !w.hold(2.5))return 1;

        // GLOSSARY: the list of LORE, its last part, and one entry open.
        app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+4);
        app.perform(S::TabBase+3);if(!w.shot("glossary") || !w.hold(2))return 1;
        const auto tale=rowOf(app.glossary().listModel(),"READING PLATES");
        if(!tale)return 1;
        app.perform(tale);if(!app.glossary().reading() || !w.shot("glossary-entry") || !w.hold(3.5))return 1;

        app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+1);
        app.perform(lookout::SettingsApp::PageBase+lookout::SettingsApp::Display);
        if(!w.shot("settings-screen") || !w.hold(2))return 1;

        // DRIVE while it records: the bars are the networks of the walk, by channel.
        app.perform(K::BarDrive);app.perform(lookout::DriveApp::Primary);
        lookout::DriveReport drive;drive.stage=lookout::DriveReport::Writing;drive.card=1;drive.fixed=drive.dated=true;drive.pace=lookout::wifidwell::Balance;drive.paceAuto=false;
        drive.elapsed=754;drive.metres=7400;drive.wifiRows=1312;drive.bleRows=487;
        app.driveReport(drive);if(!w.run(w.now()+2000))return 1;
        w.quiet();if(!w.shot("drive-live") || !w.hold(3))return 1;

        // Two told from the air, each on its own page. Not in the film.
        if(!reel.on) {
            app.perform(K::BarAlerts);if(!w.run(w.now()+500))return 1;
            const auto twin=rowOf(app.alerts().listModel(),lookout::airalert::twinWord);
            if(!twin)return 1;
            app.perform(twin);if(!w.run(w.now()+1000))return 1;
            w.quiet();if(!w.shot("air-alert"))return 1;
            app.perform(skateboard::exitAction);app.perform(K::BarAlerts);if(!w.run(w.now()+500))return 1;
            const auto gotchi=rowOf(app.alerts().listModel(),lookout::airalert::pwnagotchiWord);
            if(!gotchi)return 1;
            app.perform(gotchi);if(!w.run(w.now()+1000))return 1;
            w.quiet();if(!w.shot("air-alert-2"))return 1;
        }

        if(!savedDrive(size))return 1;
    }
    if(reel.on){std::fclose(reel.list);std::printf("Wrote %d film frames and film.txt\n",reel.count);return 0;}
    std::puts("Wrote release-*.ppm");
}
