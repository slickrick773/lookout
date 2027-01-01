// A manager's alerts reaching a handheld's pages (src/told_alerts.h, src/lookout_app.h): one board's app tells
// an alert, its frames go by a link that loses half of them, and the other board's app shows a banner, counts
// it for the tone and lists it once, as heard by the manager. Made-up names and addresses throughout.
#include "device_tracker.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include "told_alerts.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using lookout::NetworkTracker;using S=NetworkTracker::Sighting;
using lookout::airalert::Findings;
namespace recon=lookout::recon;
namespace nl=skateboard::core::nodelink;
namespace told=lookout::told;
using A=lookout::AlertsApp;
namespace {
const recon::BleWatchEntry tags[]={{0x0ABC,"","MADE UP TAG"}};
const recon::NameWatchEntry names[]={{"BENCH CAM","CAMERA"},{"BENCH MED","MADE UP MED",recon::watchWarn}};
const recon::Watchlist list{nullptr,0,tags,1,names,2};
// The same entries under another word: another sum, so a place in one list means nothing in the other.
const recon::NameWatchEntry otherNames[]={{"BENCH CAM","OTHER WORD"},{"BENCH MED","MADE UP MED",recon::watchWarn}};
const recon::Watchlist otherList{nullptr,0,tags,1,otherNames,2};
const uint8_t families[]={lookout::family::Trackers,lookout::family::Cameras,lookout::family::Other};
const uint8_t managerEnd[3]{0x02,0xA1,0x0E};
S heard(unsigned n,const char* name,int signal,uint8_t channel=6) {
    return S{{0x02,0x00,0x5E,static_cast<uint8_t>(n>>16),static_cast<uint8_t>(n>>8),static_cast<uint8_t>(n)},name,channel,20,1,static_cast<int8_t>(signal)};
}
void beacon(uint8_t out[36],const uint8_t sender[6]) {
    std::memset(out,0,36);out[0]=0x80;
    for(int i=0;i<6;++i){out[4+i]=0xFF;out[10+i]=sender[i];out[16+i]=static_cast<uint8_t>(0x02+i);}
}
struct Dice {
    uint32_t state;
    bool half() {state^=state<<13;state^=state>>17;state^=state<<5;return state>>31;}
};
// One board at the desk: its lists, what it hears from the air, and its pages.
struct Board {
    NetworkTracker networks;skateboard::core::DeviceTracker devices;Findings air;skateboard::Input input;lookout::LookoutApp* app=nullptr;
    std::vector<nl::Alert> saidOn;                 // What its app asked to have said on, on a board that manages.
    explicit Board(const recon::Watchlist& watch,bool manages=false) {
        networks.watch(&watch);devices.watch(&watch);
        lookout::LookoutFeeds feeds{};feeds.watchlist=&watch;feeds.networks=&networks.store();feeds.networkPins=&networks.pins();feeds.air=&air;
        feeds.devices=&devices.store();feeds.devicePins=&devices.pins();
        feeds.families=families;feeds.familyCount=3;
        app=new lookout::LookoutApp(input,{480,320},feeds);assert(app->valid());
        lookout::LookoutApp::Power power{};power.battery=100;power.external=true;app->power(power,100);app->tick(100);
        if(manages)app->onTold([](void* self,const nl::Alert& a){static_cast<Board*>(self)->saidOn.push_back(a);},this);
    }
    ~Board() {delete app;}
    // Every notice the pages have posted, as "TITLE|MESSAGE": a bar clears itself after ten seconds, so they
    // are written down as they come. Called after anything that may post one.
    std::vector<std::string> posted;uint32_t seen=0;
    void note() {
        if(app->notices().posted()==seen)return;
        seen=app->notices().posted();
        auto q=app->notices();std::string last;
        while(!q.empty()){last=std::string(q.front().title)+"|"+q.front().message;q.pop();}
        posted.push_back(last);
    }
    void tick(uint32_t ms) {app->tick(ms);note();}
    bool took(const nl::Alert& a,uint16_t sum,uint32_t toldMs) {const bool fresh=app->managerTold(a,sum,toldMs);note();return fresh;}
    int notices(const char* title,const char* message=nullptr) const {
        int c=0;
        for(const std::string& p:posted)if(p.rfind(std::string(title)+"|",0)==0 && (!message || p==std::string(title)+"|"+message))++c;
        return c;
    }
    // How many rows ALERTS lists for an address, and the first of them.
    int rows(const uint8_t address[6],const A::LiveAlert** first=nullptr) const {
        int c=0;
        for(uint32_t key:keys_)if(const auto* row=app->alerts().findMatch(key))if(!std::memcmp(row->address,address,6)){if(!c && first)*first=row;++c;}
        return c;
    }
    void know(uint32_t key) {keys_.push_back(key);}
    std::vector<uint32_t> keys_;
};
// The link between two boards: the manager's teller, half its frames lost, the handheld's taking. `until`
// is far enough on for everything to be said out. What the handheld's app took as new is counted.
struct Link {
    told::Teller teller{4000};told::Heard taken;Dice dice{0x0DE5C0DEu};
    uint32_t shown=0,own=0,framesLost=0,frames=0;
    void run(Board& manager,Board& hand,uint32_t fromMs,uint32_t untilMs,bool lossy=true) {
        for(uint32_t ms=fromMs;ms<=untilMs;ms+=100) {
            for(const nl::Alert& a:manager.saidOn)teller.tell(a,ms);
            manager.saidOn.clear();
            uint8_t frame[nl::maxFrame];
            if(const std::size_t size=teller.step(frame,sizeof frame,0,managerEnd,manager.app->listSum(),ms)) {
                ++frames;
                if(lossy && dice.half())++framesLost;else assert(taken.take(frame,size,managerEnd,ms));
            }
            told::Heard::One one;
            while(taken.next(one)) {
                hand.know(told::keySpace|one.alert.number);
                if(hand.took(one.alert,one.list,one.toldMs))++shown;else ++own;
            }
            hand.tick(ms);
        }
    }
};
std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
}
int main() {
    {   // A maker on the list, heard by Bluetooth Classic alone: told as it would be on low energy, and said to be BT, here and on the board beside.
        const recon::WatchEntry makers[]={{{0x02,0x00,0x5E},"MADE UP MAKER"}};const recon::Watchlist byMaker{makers,1};
        auto* manager=new Board(byMaker,true);auto* hand=new Board(byMaker);Link air;
        skateboard::core::DeviceTracker::Sighting cam{{0x02,0x00,0x5E,0,0,9},"",false,skateboard::core::noCompany,-58};cam.classic=true;cam.lowEnergy=false;
        assert(manager->devices.pass(&cam,1,1000));manager->app->tick(1000);
        assert(manager->saidOn.size()==1 && manager->app->alertsTold()==1 && manager->saidOn[0].radio==nl::AlertBluetooth && manager->saidOn[0].marks==nl::AlertClassic);
        manager->app->perform(lookout::LookoutApp::BarAlerts);
        const auto& here=manager->app->alerts().listModel();assert(here.count==1 && !std::strncmp(here.rows[0].subtitle,"HIGH BT ",8));
        manager->app->tick(1100);assert(manager->saidOn.size()==1);
        air.run(*manager,*hand,1100,40000);assert(air.shown==1);
        hand->app->perform(lookout::LookoutApp::BarAlerts);
        const auto& there=hand->app->alerts().listModel();assert(there.count==1 && std::strstr(there.rows[0].subtitle,"HIGH 4.3\" BT "));
        delete manager;delete hand;
    }
    {   // A camera the manager's nodes heard and the handheld did not: one banner, one row, the manager's.
        auto* manager=new Board(list,true);auto* hand=new Board(list);Link air;
        const S cam=heard(1,"BENCH CAM 1",-58,149);
        assert(manager->networks.pass(&cam,1,1000));manager->app->tick(1000);
        assert(manager->saidOn.size()==1 && manager->app->alertsTold()==1);
        const nl::Alert said=manager->saidOn[0];
        assert(said.level==nl::AlertHigh && said.radio==nl::AlertWifi && said.marks==0 && said.entry==2 && said.channel==149 && said.signal==-58);
        assert(!std::memcmp(said.address,cam.bssid,6) && !std::strcmp(said.name,"BENCH CAM 1"));
        manager->app->tick(2000);assert(manager->networks.pass(&cam,1,3000));manager->app->tick(3000);
        assert(manager->saidOn.size()==1);                                           // Heard again, the same telling: said on once.
        air.run(*manager,*hand,3000,40000);
        assert(air.frames==told::Teller::sayings && air.framesLost>6 && air.taken.taken()==1 && air.taken.repeats()>0 && air.shown==1 && air.own==0);
        assert(hand->app->alertsTold()==1 && hand->app->warnsTold()==0 && hand->notices("CAMERA","HIGH ALERT")==1 && hand->posted.size()==1);
        const A::LiveAlert* row=nullptr;
        assert(hand->rows(cam.bssid,&row)==1 && row->relayed && row->evidence==2 && !row->seen && row->channel==149 && row->signal==-58 && !row->ble);
        assert(!std::strcmp(row->why,"CAMERA") && !std::strcmp(row->name,"BENCH CAM 1") && !std::strcmp(row->kind,"WIFI") && row->matched==A::ByNetworkName);
        assert(hand->app->alertsNow()==1 && hand->app->alerts().unseen()==1);
        // The row says whose hearing it was, and so does its page.
        hand->app->perform(lookout::LookoutApp::BarAlerts);
        const auto& rows=hand->app->alerts().listModel();
        assert(rows.count==1 && !std::strcmp(rows.rows[0].label,"CAMERA") && std::strstr(rows.rows[0].subtitle,"HIGH 4.3\" WIFI"));
        hand->app->perform(lookout::SectionApp::RowBase);
        hand->app->perform(hand->app->alerts().cardModel().footer[0].action);          // DETAILS.
        assert(field(hand->app->alerts(),"HEARD BY")=="4.3\" HANDHELD" && field(hand->app->alerts(),"KIND")=="WIFI" && field(hand->app->alerts(),"MATCHED")=="NETWORK NAME");
        // ACK here is this board's own: the manager's page is as it was.
        hand->app->perform(lookout::LookoutApp::BarHome);hand->app->perform(lookout::LookoutApp::HomeAck);hand->tick(40100);
        assert(hand->app->alerts().unseen()==0 && hand->rows(cam.bssid,&row)==1 && row->seen && manager->app->alerts().unseen()==1);
        // A minute on with nothing more said, it is listed as not recent, as this board's own would be.
        hand->app->tick(130000);hand->app->perform(lookout::LookoutApp::BarAlerts);
        assert(hand->rows(cam.bssid)==1 && std::strstr(hand->app->alerts().listModel().rows[0].subtitle,"NOT RECENT"));
        delete manager;delete hand;
    }
    {   // The handheld heard it itself first: the manager's word of the same address is not told again.
        auto* manager=new Board(list,true);auto* hand=new Board(list);Link air;
        const S cam=heard(2,"BENCH CAM 2",-70);
        assert(hand->networks.pass(&cam,1,900));hand->tick(900);
        assert(hand->app->alertsTold()==1 && hand->notices("CAMERA")==1);
        assert(manager->networks.pass(&cam,1,1000));manager->app->tick(1000);
        air.run(*manager,*hand,1000,40000,false);
        assert(air.taken.taken()==1 && air.shown==0 && air.own==1 && hand->app->alertsTold()==1 && hand->notices("CAMERA")==1);
        const A::LiveAlert* row=nullptr;
        assert(hand->rows(cam.bssid)==0 && hand->app->alerts().count()==1);          // One row, and it is this board's own.
        hand->app->perform(lookout::LookoutApp::BarAlerts);
        assert(hand->app->alerts().listModel().count==1 && !std::strstr(hand->app->alerts().listModel().rows[0].subtitle,"4.3"));
        (void)row;delete manager;delete hand;
    }
    {   // The manager told it first, and the handheld then hears it too: no second banner, and one row, its own.
        auto* manager=new Board(list,true);auto* hand=new Board(list);Link air;
        const S cam=heard(3,"BENCH CAM 3",-66);
        assert(manager->networks.pass(&cam,1,1000));manager->app->tick(1000);
        air.run(*manager,*hand,1000,5000,false);
        assert(air.shown==1 && hand->app->alertsTold()==1 && hand->rows(cam.bssid)==1);
        assert(hand->networks.pass(&cam,1,6000));hand->tick(6000);
        assert(hand->app->alertsTold()==1 && hand->notices("CAMERA")==1);
        hand->app->perform(lookout::LookoutApp::BarAlerts);
        assert(hand->app->alerts().count()==1 && hand->rows(cam.bssid)==0 && !std::strstr(hand->app->alerts().listModel().rows[0].subtitle,"4.3"));
        air.run(*manager,*hand,6100,40000,false);                                    // The rest of its sayings change nothing.
        assert(air.shown==1 && hand->app->alertsTold()==1 && hand->app->alerts().count()==1);
        // Well past the time an acknowledgement lasts, the manager tells of it afresh and this board has not
        // heard it since: it is new again here, and listed beside this board's own old hearing of it.
        const uint32_t later=6000+A::ackEndsMs+5000;
        nl::Alert again;again.level=nl::AlertHigh;again.radio=nl::AlertWifi;again.entry=2;std::memcpy(again.address,cam.bssid,6);again.number=77;
        std::snprintf(again.name,sizeof again.name,"BENCH CAM 3");
        hand->tick(later);hand->know(told::keySpace|77);
        assert(hand->took(again,manager->app->listSum(),later) && hand->app->alertsTold()==2 && hand->notices("CAMERA","HIGH ALERT")==2);
        hand->tick(later+100);
        assert(hand->app->alerts().count()==2 && hand->app->alerts().findMatch(told::keySpace|77) && hand->app->alerts().findMatch(told::keySpace|77)->relayed);
        delete manager;delete hand;
    }
    {   // A handheld with another list cannot name the entry: it says so, at the manager's level.
        auto* manager=new Board(list,true);auto* hand=new Board(otherList);Link air;
        assert(manager->app->listSum() && manager->app->listSum()!=hand->app->listSum());
        const S cam=heard(4,"BENCH CAM 4",-61);
        assert(manager->networks.pass(&cam,1,1000));manager->app->tick(1000);
        air.run(*manager,*hand,1000,40000);
        const A::LiveAlert* row=nullptr;
        assert(air.shown==1 && hand->notices("4.3\" ALERT","HIGH ALERT")==1 && hand->rows(cam.bssid,&row)==1);
        assert(!std::strcmp(row->why,"4.3\" ALERT") && !std::strcmp(row->name,"BENCH CAM 4") && row->matched==A::ByUnknown && row->relayed && !*row->what);
        delete manager;delete hand;
    }
    {   // TELL ME is each board's own. The manager set to say nothing aloud still says it on; a handheld set
        // to HIGH ONLY lists a medium and raises no banner for it.
        auto* manager=new Board(list,true);auto* hand=new Board(list);Link air;
        auto quiet=manager->app->settings().values();quiet.alertMinimum=2;manager->app->loadSettings(quiet);
        auto high=hand->app->settings().values();high.alertMinimum=1;hand->app->loadSettings(high);
        const S med=heard(5,"BENCH MED 5",-73),cam=heard(6,"BENCH CAM 6",-52);
        const S both[]={med,cam};
        assert(manager->networks.pass(both,2,1000));manager->app->tick(1000);
        assert(manager->saidOn.size()==2 && manager->app->alertsTold()==0 && manager->app->warnsTold()==0);
        air.run(*manager,*hand,1000,40000);
        const A::LiveAlert* row=nullptr;
        assert(air.shown==2 && hand->app->alertsTold()==1 && hand->app->warnsTold()==0 && hand->notices("CAMERA")==1 && hand->notices("MADE UP MED")==0);
        assert(hand->rows(med.bssid,&row)==1 && row->evidence==1 && row->relayed && hand->rows(cam.bssid)==1);
        delete manager;delete hand;
    }
    {   // A family switched off on the handheld: the manager's word of one of that family is let go there.
        auto* manager=new Board(list,true);auto* hand=new Board(list);Link air;
        auto off=hand->app->settings().values();off.cameras=false;hand->app->loadSettings(off);
        const S cam=heard(7,"BENCH CAM 7",-52);
        assert(manager->networks.pass(&cam,1,1000));manager->app->tick(1000);
        air.run(*manager,*hand,1000,40000);
        assert(air.taken.taken()==1 && air.shown==0 && air.own==1 && hand->app->alertsTold()==0 && hand->rows(cam.bssid)==0);
        delete manager;delete hand;
    }
    {   // What the manager tells from the air: a Pwnagotchi's beacon, a medium, with the air's own word.
        auto* manager=new Board(list,true);auto* hand=new Board(list);Link air;
        uint8_t frame[36];beacon(frame,lookout::airalert::pwnagotchiSender);
        manager->air.frame(frame,36,-49,1,1000);manager->app->tick(1000);
        assert(manager->saidOn.size()==1 && manager->saidOn[0].marks==nl::AlertOffList && manager->saidOn[0].entry==told::Pwnagotchi && manager->saidOn[0].level==nl::AlertWarn);
        manager->air.frame(frame,36,-49,1,2000);manager->app->tick(2000);assert(manager->saidOn.size()==1);   // The same time: once.
        air.run(*manager,*hand,2000,30000);
        const A::LiveAlert* row=nullptr;
        assert(air.shown==1 && hand->app->warnsTold()==1 && hand->notices("PWNAGOTCHI","MED ALERT")==1);
        assert(hand->rows(lookout::airalert::pwnagotchiSender,&row)==1 && row->relayed && row->matched==A::ByAir && !std::strcmp(row->kind,"PWNAGOTCHI") && !std::strcmp(row->why,"PWNAGOTCHI"));
        // The handheld's own radio then hears the same beacon: no second banner, and one row, its own.
        hand->air.frame(frame,36,-80,1,30500);hand->tick(30500);hand->tick(30600);
        assert(hand->app->warnsTold()==1 && hand->notices("PWNAGOTCHI")==1 && hand->rows(lookout::airalert::pwnagotchiSender)==0 && hand->app->alerts().count()==1);
        // With RADIOS + TOOLS off here, what the manager tells from the air is let go.
        auto* deaf=new Board(list);auto off=deaf->app->settings().values();off.gear=false;deaf->app->loadSettings(off);
        nl::Alert pwn=told::fromAir([&]{Findings::Event e{};e.label=lookout::airalert::pwnagotchiWord;e.evidence=1;std::memcpy(e.address,lookout::airalert::pwnagotchiSender,6);return e;}());
        assert(!deaf->took(pwn,0,100) && deaf->app->warnsTold()==0);
        delete manager;delete hand;delete deaf;
    }
    {   // A twin's network name comes whole, and the card says it.
        auto* hand=new Board(list);
        Findings::Event e{};e.label=lookout::airalert::twinWord;e.evidence=1;e.signal=-44;e.channel=11;
        const uint8_t twin[6]{0x02,0x00,0x5E,0x00,0x09,0x01};std::memcpy(e.address,twin,6);std::snprintf(e.name,sizeof e.name,"HARBOR CAFE GUEST WIFI");
        nl::Alert a=told::fromAir(e);a.number=9;
        hand->tick(500);assert(hand->took(a,0,500));hand->tick(600);
        hand->app->perform(lookout::LookoutApp::BarAlerts);hand->app->perform(lookout::SectionApp::RowBase);
        assert(!std::strcmp(hand->app->alerts().cardModel().named,"HARBOR CAFE GUEST WIFI"));
        // A level, a radio or a rule this build does not know: read, and let go or left unnamed.
        nl::Alert odd=a;odd.number=10;odd.level=9;assert(!hand->took(odd,0,700));
        odd=a;odd.number=11;odd.radio=7;assert(!hand->took(odd,0,700));
        odd=a;odd.number=12;odd.entry=99;odd.address[5]=2;assert(hand->took(odd,0,700) && hand->notices("4.3\" ALERT")==1);
        delete hand;
    }
    {   // The other way: a handheld that is a node tells the manager what only its own radio heard, and the manager lists it as a handheld's.
        auto* hand=new Board(list,true);auto* manager=new Board(list,true);manager->app->managerBoard();
        uint8_t frame[36];beacon(frame,lookout::airalert::pwnagotchiSender);
        hand->air.frame(frame,36,-51,11,1000);hand->app->tick(1000);assert(hand->saidOn.size()==1 && told::handedOn(hand->saidOn[0]));
        told::Teller teller{70};teller.tell(hand->saidOn[0],1000);
        uint8_t out[nl::maxFrame];const uint8_t end[3]{1,2,3};told::Heard taken;
        std::size_t size=teller.step(out,sizeof out,0,end,0,1000);assert(size);teller.notSent();assert(teller.unfinished()==1);   // Not acknowledged: said again.
        unsigned frames=0;
        for(uint32_t ms=2000;ms<20000;ms+=1000)if((size=teller.step(out,sizeof out,0,end,0,ms))){++frames;assert(taken.take(out,size,end,ms));teller.arrived();}
        assert(frames==3 && !teller.unfinished() && taken.taken()==1);                       // Acknowledged: twice more, and done.
        told::Heard::One one;assert(taken.next(one));manager->know(told::keySpace|one.alert.number);
        assert(manager->took(one.alert,one.list,one.toldMs) && manager->notices("PWNAGOTCHI","MED ALERT")==1 && manager->saidOn.empty());   // Told, and not said on: no echo.
        manager->tick(21000);const A::LiveAlert* row=nullptr;
        assert(manager->rows(lookout::airalert::pwnagotchiSender,&row)==1 && row->relayed && row->channel==11);
        manager->app->perform(lookout::LookoutApp::BarAlerts);
        assert(std::strstr(manager->app->alerts().listModel().rows[0].subtitle,"3.5\" WIFI") && !std::strstr(manager->app->alerts().listModel().rows[0].subtitle,"4.3"));
        char line[208];assert(told::matchRow(line,sizeof line,2000,one.alert,"PWNAGOTCHI",nullptr,true) && std::strstr(line,"2000,HAND WIFI,PWNAGOTCHI,WARN,DE:AD:BE:EF:DE:AD,,11,-51,,"));
        // A twin and a match of the list are the manager's to find: not handed on.
        Findings::Event e{};e.label=lookout::airalert::twinWord;e.evidence=1;assert(!told::handedOn(told::fromAir(e)));
        e.label=lookout::airalert::floodWord;e.evidence=2;assert(told::handedOn(told::fromAir(e)));
        nl::Alert listed;listed.entry=told::DeauthFlood;assert(!told::handedOn(listed));
        delete hand;delete manager;
    }
    std::printf("told alerts on the pages: one banner and one row for what the manager told, its own hearing not told twice either way, another list, TELL ME, a family off, the air's three\n");
}
