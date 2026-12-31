// Alerts on the board that manages the nodes, as the handheld has them (src/manager_alerts.h): told again, the
// holder's own devices kept through a restart, a tag's places from the handheld followed, a new notice lighting
// a dimmed screen, and what a drone says of itself from a frame the board's own radio heard. One board at the
// desk, wired as the firmware wires its own, with what nodes hand over going in by the node link's own frames.
// Made-up names, locally administered addresses and a made-up place within a degree of 0,0 throughout.
#include "drone_relay.h"
#include "device_tracker.h"
#include "lookout_app.h"
#include "manager_alerts.h"
#include "twin_room.h"
#include "manager_solo.h"
#include "manager_feed.h"
#include "network_tracker.h"
#include "skateboard/backlight_policy.h"
#include "told_alerts.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
namespace nl=skateboard::core::nodelink;
namespace recon=lookout::recon;
namespace alerts=lookout::manager::alerts;
using lookout::MineList;using lookout::manager::Feed;using lookout::manager::Heard;
using Keep=alerts::MineKeep;using App=lookout::LookoutApp;
namespace {
constexpr uint32_t second=1000,minute=60000;
// The list: a tag that alerts only by staying, a camera by its maker's number, a camera by its network's name,
// and a drone by what its network broadcasts.
const recon::BleWatchEntry signs[]={{0x0ABC,"","MADE UP TAG",recon::watchCorroborate,0,0xFFFF,10},{0x0DEF,"","MADE UP CAM"}};
const recon::NameWatchEntry names[]={{"BENCH CAM","CAMERA"},{"","DRONE ID",recon::watchAlert,recon::networkRemoteId}};
const recon::Watchlist list{nullptr,0,signs,2,names,2};
const uint8_t families[]={lookout::family::Trackers,lookout::family::Cameras,lookout::family::Cameras,lookout::family::Drones};
const uint8_t node[3]{0x02,0xB0,0x01},handEnd[3]{0x02,0xC5,0x01};
const uint8_t tag[6]{0x42,0,0,0,0,1},bleCam[6]{0x42,0,0,0,0,2},drone[6]{0x02,0x00,0x5E,0,0,0x77};
constexpr double north=0.5,east=0.5;                     // Nowhere: a made-up place.
// The chip's store, as much of it as the list needs: what it holds, and whether it reads and takes a write.
struct Store {
    Keep::Record state=Keep::Record::Nothing;MineList::Saved data{};std::size_t bytes=0;bool takes=true;int reads=0,writes=0,refusals=0;
    Keep::Kept read() {++reads;Keep::Kept k;k.state=state;k.data=data;k.bytes=bytes;return k;}
    bool write(const MineList::Saved& s) {
        if(!takes){++refusals;return false;}
        data=s;bytes=sizeof s;state=Keep::Record::Loaded;++writes;return true;
    }
    void holds(const MineList& kept) {data=kept.saved();bytes=sizeof data;state=Keep::Record::Loaded;}
};
lookout::DroneFacts* heardBy=nullptr;                    // Whose facts the radio's readers fill: one board at a time here.
struct Board {
    std::unique_ptr<lookout::NetworkTracker> wifi=std::make_unique<lookout::NetworkTracker>();
    std::unique_ptr<lookout::DeviceTracker> ble=std::make_unique<lookout::DeviceTracker>();
    std::unique_ptr<lookout::ProbeTracker> probers=std::make_unique<lookout::ProbeTracker>();
    std::unique_ptr<Feed> feed=std::make_unique<Feed>(*wifi,*ble);
    std::unique_ptr<lookout::TagPlaces> places=std::make_unique<lookout::TagPlaces>();
    std::unique_ptr<lookout::DroneFacts> drones=std::make_unique<lookout::DroneFacts>();
    Heard hand;Keep keep;alerts::NoticeWake wake;skateboard::BacklightPolicy lamp;lookout::told::Teller teller{100};Store& store;
    skateboard::Input input;std::unique_ptr<App> app;
    uint32_t now=0,next=0;int marked=0,asked=0;uint16_t said=0;std::vector<nl::Alert> saidOn;
    // `again` and `along`: with what this work adds, or the board as it was before it.
    explicit Board(Store& kept,bool again=true,bool along=true):store(kept) {
        wifi->watch(&list);ble->watch(&list);probers->watch(&list);
        if(again){wifi->alertAgainAfter(alerts::againMinutes);ble->alertAgainAfter(alerts::againMinutes);probers->alertAgainAfter(alerts::againMinutes);}
        wifi->onMarked([](void* self,const recon::NetworkRow&,uint16_t){++static_cast<Board*>(self)->marked;},this);
        ble->onMarked([](void* self,const recon::DeviceRow&,uint16_t){++static_cast<Board*>(self)->marked;},this);
        probers->onMarked([](void* self,const recon::DeviceRow&,uint16_t){++static_cast<Board*>(self)->marked;},this);
        feed->wifiDevices(probers.get(),nullptr);
        lookout::LookoutFeeds feeds{};
        feeds.watchlist=&list;feeds.families=families;feeds.familyCount=4;
        feeds.networks=&wifi->store();feeds.networkPins=&wifi->pins();feeds.devices=&ble->store();feeds.devicePins=&ble->pins();feeds.probes=&probers->store();
        if(along) {
            feeds.drones=drones.get();feeds.tagPlaces=places.get();
            ble->onStaying([](void* self,const recon::DeviceRow& r) {
                auto* b=static_cast<Board*>(self);++b->asked;
                return alerts::cameAlong(*b->places,b->hand,r.address,b->now);
            },this);
            heardBy=drones.get();
            skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,std::size_t size){heardBy->heard(address,messages,size);};
        }
        app=std::make_unique<App>(input,skateboard::Size{800,480},feeds);assert(app->valid());
        // Said on to the handhelds beside it, each telling under a number of its own (told_alerts.h).
        app->onTold([](void* self,const nl::Alert& a) {
            auto* b=static_cast<Board*>(self);nl::Alert told=a;told.number=b->teller.tell(a,b->now);b->saidOn.push_back(told);
        },this);
        keep.load(app->alerts().mine(),store.read());        // Before the first paint.
    }
    ~Board() {if(heardBy==drones.get()){heardBy=nullptr;skateboard::core::remoteIdHeard()=nullptr;}}
    // One turn of the board's loop.
    void step(uint32_t ms) {
        now=ms;
        if(feed->step(ms))app->wifiPass(ms,0);
        keep.step(app->alerts().mine(),ms,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);});
        App::Power p;p.battery=100;p.external=true;p.card=1;p.nodesOn=true;p.nodes=1;p.wifiPasses=p.blePasses=feed->counts().passes;
        const alerts::Place here=alerts::placeOf(hand,ms);
        p.gps=hand.any() && hand.sinceMs(ms)<Heard::otherFreshMs;p.fix=here.fix?1:0;p.latitude=here.latitude;p.longitude=here.longitude;
        app->power(p,ms);app->tick(ms);
        lamp.after(app->dimAfterMs());
        if(wake.step(app->noticesTold()))lamp.wake(ms);
    }
    void run(uint32_t until) {for(;next<=until;next+=100)step(next);}
    // What a node hands over, by the link's own frames.
    void network(const uint8_t address[6],const char* name,uint8_t flags=0,int8_t signal=-60) {
        uint8_t out[nl::maxFrame];nl::ReportWriter w(out,sizeof out);assert(w.begin(0,node,++said));
        nl::Network n;std::memcpy(n.bssid,address,6);n.channel=6;n.security=1;n.signal=signal;n.flags=flags;std::snprintf(n.name,sizeof n.name,"%s",name);
        assert(w.add(n) && feed->take(out,w.size(),0));
    }
    void device(const uint8_t address[6],uint16_t company,int8_t signal=-60) {
        uint8_t out[nl::maxFrame];nl::BluetoothWriter w(out,sizeof out);assert(w.begin(0,node));
        skateboard::core::BleHeard d;std::memcpy(d.address,address,6);d.randomAddress=true;d.signal=signal;d.company=company;
        assert(w.add(d) && feed->take(out,w.size(),0));
    }
    void asking(const uint8_t address[6],const char* name) {
        uint8_t out[nl::maxFrame];nl::DevicesWriter w(out,sizeof out);assert(w.begin(0,node));
        skateboard::core::HeardDevice d;d.probe=true;std::memcpy(d.address,address,6);d.signal=-60;d.channel=6;std::snprintf(d.asked,sizeof d.asked,"%s",name);
        assert(w.add(d) && feed->take(out,w.size(),0));
    }
    // What the handheld followed says of where it is.
    void position(double latitude,double longitude,bool fix=true) {
        nl::PositionNow p;
        if(fix){p.marks=nl::HasFix;p.latitudeE7=nl::degreesE7(latitude);p.longitudeE7=nl::degreesE7(longitude);}
        assert(hand.take(handEnd,p,now));
    }
    uint32_t told() const {return app->alertsTold();}
    // An alert's page, opened from ALERTS as a finger would: its first row, then DETAILS.
    void openFirst() {
        app->perform(App::BarAlerts);app->perform(lookout::SectionApp::RowBase);
        app->perform(app->alerts().cardModel().footer[0].action);
    }
    std::string field(const char* label) const {
        const auto& d=app->alerts().detailModel();
        for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
        return {};
    }
    bool button(const char* label) const {const auto& c=app->alerts().detailModel().footer[0];return c.label && !std::strcmp(c.label,label);}
};
// A ride: the handheld says its place each second, 15 m/s north, and a node hands the tag over every two.
// `silentFrom`: the handheld is not heard from then on. Returns when the tag was told, or 0.
uint32_t ride(Board& b,uint32_t until,bool fix=true,uint32_t silentFrom=0xFFFFFFFFu,double metresASecond=15) {
    uint32_t toldAt=0;
    for(uint32_t ms=b.next;ms<=until;ms+=second) {
        b.run(ms);
        if(ms<silentFrom)b.position(north+ms/1000.0*metresASecond/111320.0,east,fix);
        if(ms%2000==0)b.device(tag,0x0ABC);
        if(!toldAt && b.told())toldAt=ms;
    }
    return toldAt;
}
void four(std::vector<uint8_t>& m,std::size_t at,int32_t v) {for(int i=0;i<4;++i)m[at+i]=static_cast<uint8_t>(uint32_t(v)>>(8*i));}
// A drone's beacon as the radio hands it over, without its check bytes: its address, a name, then what it says
// of itself. Made up here: a serial number, where it is, where its pilot is, the pilot's own number.
std::vector<uint8_t> droneBeacon(const uint8_t sender[6],bool says=true) {
    std::vector<uint8_t> f(36,0);f[0]=0x80;
    for(int i=0;i<6;++i){f[4+i]=0xFF;f[10+i]=sender[i];f[16+i]=sender[i];}
    const char* name="MADE UP UAS";f.push_back(0);f.push_back(static_cast<uint8_t>(std::strlen(name)));f.insert(f.end(),name,name+std::strlen(name));
    if(!says)return f;
    std::vector<uint8_t> id(25,0),where(25,0),pilot(25,0),own(25,0);
    id[0]=0x02;id[1]=0x12;std::memcpy(&id[2],"TESTSERIAL0001ABCDEF",20);
    where[0]=0x12;where[1]=0x22;where[2]=90;where[3]=40;four(where,5,nl::degreesE7(north+0.01));four(where,9,nl::degreesE7(east));where[17]=(1000+60)*2&255;where[18]=(1000+60)*2>>8;
    pilot[0]=0x42;pilot[1]=1;four(pilot,2,nl::degreesE7(north));four(pilot,6,nl::degreesE7(east+0.0005));
    own[0]=0x52;std::memcpy(&own[2],"TEST-PILOT-000000001",20);
    std::vector<uint8_t> field={0xFA,0x0B,0xBC,0x0D,7,0xF2,25,4};
    for(const auto* m:{&id,&where,&pilot,&own})field.insert(field.end(),m->begin(),m->end());
    f.push_back(221);f.push_back(static_cast<uint8_t>(field.size()));f.insert(f.end(),field.begin(),field.end());
    return f;
}
}
int main() {
    {   // Told again: a camera a node hands over is told once while it is heard, and again when it is heard
        // after two minutes unheard, with a new number for the card's log and for the handhelds beside it.
        Store store;Board b(store);
        const uint8_t cam[6]{0x02,0x00,0x5E,0,0,1};
        b.run(1000);b.network(cam,"BENCH CAM 1");b.run(2000);
        assert(b.told()==1 && b.marked==1 && b.saidOn.size()==1 && b.feed->counts().passes==2);
        // At every visit for a minute. A pass is every two seconds, so the last that holds it is at 58 s.
        for(uint32_t ms=4000;ms<=60000;ms+=4000){b.network(cam,"BENCH CAM 1");b.run(ms);}
        assert(b.told()==1 && b.marked==1 && b.saidOn.size()==1);
        b.run(175000);b.network(cam,"BENCH CAM 1");b.run(176000);                                     // Unheard one pass short of two minutes: the same visit still.
        assert(b.told()==1 && b.marked==1 && b.saidOn.size()==1);
        b.run(295000);b.network(cam,"BENCH CAM 1");b.run(296000);                                     // Unheard two minutes to the pass: the second time by.
        assert(b.told()==2 && b.marked==2 && b.saidOn.size()==2 && b.saidOn[1].level==nl::AlertHigh && !std::memcmp(b.saidOn[1].address,cam,6));
        assert(b.saidOn[1].number!=b.saidOn[0].number && b.app->alerts().count()==1);                 // A telling of its own to the handhelds beside it; one row here still.
        // A Bluetooth device and a device asking for a network, the same way: all three lists.
        const uint8_t asker[6]{0x02,0x00,0x5E,0,0,9};
        b.device(bleCam,0x0DEF);b.asking(asker,"BENCH CAM 1");b.run(298000);
        assert(b.told()==4 && b.app->alerts().count()==3 && b.marked==4 && b.saidOn.size()==4);
        b.run(415000);b.device(bleCam,0x0DEF);b.asking(asker,"BENCH CAM 1");b.run(416000);            // A pass short.
        assert(b.told()==4 && b.marked==4 && b.saidOn.size()==4);
        b.run(535000);b.device(bleCam,0x0DEF);b.asking(asker,"BENCH CAM 1");b.run(536000);
        assert(b.told()==6 && b.marked==6 && b.saidOn.size()==6 && b.app->alerts().count()==3);
        // The board as it was: once, and never again.
        Store other;Board was(other,false);
        was.run(1000);was.network(cam,"BENCH CAM 1");was.run(2000);assert(was.told()==1);
        was.run(295000);was.network(cam,"BENCH CAM 1");was.run(296000);
        was.device(bleCam,0x0DEF);was.asking(asker,"BENCH CAM 1");was.run(298000);
        was.run(535000);was.device(bleCam,0x0DEF);was.asking(asker,"BENCH CAM 1");was.run(536000);
        assert(was.told()==3 && was.marked==3 && was.saidOn.size()==3);
    }
    {   // A tag that came along: heard in three places far apart over five minutes, the places being where the
        // handheld followed said it was. Told then, and not at its ten minutes.
        Store store;Board b(store);
        const uint32_t toldAt=ride(b,7*minute);
        assert(toldAt>=5*minute && toldAt<=5*minute+4*second && b.told()==1 && b.places->count(tag)==3 && b.asked>100);
        b.openFirst();
        assert(b.field("HEARD IN")=="3 PLACES" && b.field("REASON")=="CAME ALONG");
        // Standing still: one place, and the clock alone, at its ten minutes.
        Store s2;Board still(s2);
        const uint32_t byClock=ride(still,11*minute,true,0xFFFFFFFFu,0);
        assert(byClock>=10*minute && byClock<=10*minute+4*second && still.places->count(tag)==1);
        still.openFirst();assert(still.field("HEARD IN")=="1 PLACE" && still.field("REASON")=="10 MIN LATER");
        // No handheld heard, or one with no fix: no place at all, and the clock alone.
        Store s3;Board alone(s3);
        const uint32_t silent=ride(alone,11*minute,true,0);
        assert(silent>=10*minute && alone.places->count(tag)==0 && !alerts::placeOf(alone.hand,alone.now).fix);
        Store s4;Board blind(s4);
        assert(ride(blind,11*minute,false)>=10*minute && blind.places->count(tag)==0);
        // The handheld lost after the second place: what it last said grows old, and no third place is taken from it.
        Store s5;Board lost(s5);
        assert(ride(lost,11*minute,true,40*second)>=10*minute && lost.places->count(tag)==2);
        // The board as it was: the clock alone, and the page says nothing of places.
        Store s6;Board was(s6,true,false);
        assert(ride(was,11*minute)>=10*minute && was.asked==0);
        was.openFirst();assert(was.field("HEARD IN").empty() && was.field("REASON")=="10 MIN LATER");
    }
    {   // Where the board is: what the handheld followed last said, for ten seconds.
        Heard hand;
        assert(!alerts::placeOf(hand,0).fix);
        nl::PositionNow p;p.marks=nl::HasFix;p.latitudeE7=nl::degreesE7(north);p.longitudeE7=nl::degreesE7(-east);
        assert(hand.take(handEnd,p,1000));
        const auto here=alerts::placeOf(hand,1000);
        assert(here.fix && here.latitude>0.4999999 && here.latitude<0.5000001 && here.longitude<-0.4999999 && here.longitude>-0.5000001);
        assert(alerts::placeOf(hand,1000+Heard::otherFreshMs-1).fix && !alerts::placeOf(hand,1000+Heard::otherFreshMs).fix);
        nl::PositionNow none;assert(hand.take(handEnd,none,2000) && !alerts::placeOf(hand,2000).fix);       // It lost its fix: no place, not the last one.
    }
    {   // What is told from the air has the board's place on its card line, a twin and a flood alike, and none once the
        // handheld has not been heard for ten seconds.
        using lookout::airalert::Findings;using lookout::airalert::Net;
        static alerts::AirPlace at;assert(!at.now().fixed);
        Heard hand;nl::PositionNow p;p.marks=nl::HasFix;p.latitudeE7=nl::degreesE7(north);p.longitudeE7=nl::degreesE7(-east);
        const auto lines=[&](uint32_t handAt,uint32_t foundAt) {
            assert(hand.take(handEnd,p,handAt));at.set(alerts::placeOf(hand,foundAt));
            WatchedAir air{[]{return at.now();}};
            const uint8_t locked[6]{0x06,0,0x5E,0,1,1},open[6]{0x02,0,0x5E,0,1,2};
            const Net nets[]={{"BENCH NET",locked,false},{"BENCH NET",open,true}};const int8_t dbm[]={-60,-70};const uint8_t ch[]={1,6};
            air.networks(nets,2,dbm,ch,foundAt);air.networks(nets,2,dbm,ch,foundAt+lookout::airalert::TwinWatch::holdMs);
            uint8_t kick[26]{0xC0,0};std::memset(kick+4,0xFF,6);std::memcpy(kick+10,locked,6);std::memcpy(kick+16,locked,6);
            for(int i=0;i<30;++i)air.frame(kick,sizeof kick,-50,1,foundAt+static_cast<uint32_t>(i)*20);
            std::vector<std::string> out;
            air.drainLog([&](const Findings::Event& e){char row[208];assert(lookout::airalert::matchRow(row,sizeof row,e));out.push_back(row);return true;});
            return out;
        };
        const auto ends=[](const std::string& row,const char* with){const std::string w=with;return row.size()>=w.size() && !row.compare(row.size()-w.size(),w.size(),w);};
        auto got=lines(1000,1000+Heard::otherFreshMs-1);
        assert(got.size()==2 && ends(got[0],",0.500000,-0.500000\n") && ends(got[1],",0.500000,-0.500000\n"));
        got=lines(50000,50000+Heard::otherFreshMs);
        assert(got.size()==2 && ends(got[0],",,\n") && ends(got[1],",,\n"));
        alerts::Place other;other.fix=true;other.latitude=-north;other.longitude=east;at.set(other);   // South and east: each keeps its own sign.
        assert(at.now().fixed && at.now().latitudeE6==-500000 && at.now().longitudeE6==500000);
        at.set(alerts::Place{});assert(!at.now().fixed);
    }
    {   // THIS IS MINE, tapped on an alert's page, is in the store at once, and holds through a restart.
        Store store;const uint8_t cam[6]{0x02,0x00,0x5E,0,0,3};
        {
            Board b(store);
            assert(b.keep.state()==Keep::Record::Nothing && store.reads==1);
            b.run(1000);b.network(cam,"BENCH CAM 3");b.run(2000);assert(b.told()==1);
            b.openFirst();assert(b.button("MINE"));
            b.app->perform(lookout::SectionApp::ButtonA);
            assert(b.app->alerts().mine().has(cam) && store.writes==0 && !b.keep.saved(b.app->alerts().mine()));
            b.run(2100);
            assert(store.writes==1 && store.data.count==1 && !std::memcmp(store.data.address[0],cam,6) && b.keep.saved(b.app->alerts().mine()) && b.button("NOT MINE"));
            b.run(60000);assert(store.writes==1 && store.reads==1);                               // Once: nothing more to save, and the store not asked again.
        }
        {   // The same board started again: the list is the kept one before anything is heard, nothing is
            // written at a start, and the camera is listed as the holder's own and not told.
            Board b(store);
            assert(b.keep.loaded() && b.app->alerts().mine().count()==1 && b.app->alerts().mine().has(cam) && store.writes==1);
            b.run(1000);b.network(cam,"BENCH CAM 3");b.run(2000);
            assert(b.told()==0 && b.app->alerts().count()==1 && b.app->alerts().unseen()==0 && b.saidOn.empty());
            b.openFirst();assert(b.field("STATE")=="YOURS" && b.button("NOT MINE"));
            b.app->perform(lookout::SectionApp::ButtonA);b.run(2100);                            // NOT MINE: taken off, and that is kept too.
            assert(!b.app->alerts().mine().has(cam) && store.writes==2 && store.data.count==0);
        }
        {Board b(store);assert(b.keep.loaded() && b.app->alerts().mine().count()==0);b.run(1000);b.network(cam,"BENCH CAM 3");b.run(2000);assert(b.told()==1);}
    }
    const uint8_t x[6]{0x42,0,0,0,1,1},y[6]{0x42,0,0,0,1,2},z[6]{0x42,0,0,0,1,3};
    {   // A write the store refused is not called saved, and is tried again ten seconds on.
        Store store;MineList mine;Keep keep;keep.load(mine,store.read());
        const auto step=[&](uint32_t ms){return keep.step(mine,ms,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);});};
        assert(!step(0) && store.writes==0);
        store.takes=false;assert(mine.add(x));
        assert(step(1000) && store.refusals==1 && !keep.saved(mine) && keep.refused()==1);
        assert(!step(1001) && !step(10999) && store.refusals==1);
        assert(step(11000) && store.refusals==2);
        store.takes=true;assert(!step(20999) && step(21000) && store.writes==1 && keep.saved(mine) && keep.writes()==1 && store.data.count==1);
        assert(!step(21001) && !step(120000) && store.writes==1);
        // The clock going round does not hold a save back.
        store.takes=false;mine.add(y);assert(step(0xFFFFFF00u));store.takes=true;
        assert(!step(0xFFFFFF00u+9999) && step(0xFFFFFF00u+10000) && store.data.count==2);
    }
    {   // A store that cannot be read is never written over. It is asked again when there is something to save,
        // and what it then holds is joined to what the screen holds.
        Store store;MineList kept;assert(kept.add(x));store.holds(kept);
        store.state=Keep::Record::Unreadable;
        MineList mine;Keep keep;keep.load(mine,store.read());
        const auto step=[&](uint32_t ms){return keep.step(mine,ms,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);});};
        assert(keep.state()==Keep::Record::Unreadable && mine.count()==0 && !step(0) && store.reads==1);
        assert(mine.add(y) && step(1000) && store.reads==2 && store.writes==0 && store.data.count==1 && !keep.saved(mine));
        assert(!step(5000) && store.reads==2);                                                    // Not asked every turn.
        store.state=Keep::Record::Loaded;                                                         // It reads again.
        const uint32_t loads=mine.loads();
        assert(step(11000) && store.writes==1 && keep.loaded() && keep.saved(mine));
        assert(mine.count()==2 && mine.has(x) && mine.has(y) && mine.loads()==loads+1);           // The pages make their list again.
        assert(store.data.count==2 && !std::memcmp(store.data.address[0],x,6) && !std::memcmp(store.data.address[1],y,6));   // What was kept comes first.
    }
    {   // NOT MINE while the kept list could not be read holds when it reads: the device is taken out of that too.
        Store store;MineList kept;assert(kept.add(x) && kept.add(z));store.holds(kept);
        store.state=Keep::Record::Unreadable;
        MineList mine;Keep keep;keep.load(mine,store.read());
        const auto step=[&](uint32_t ms){return keep.step(mine,ms,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);});};
        assert(mine.add(x) && step(1000) && store.writes==0);            // Added on the screen, not knowing it was kept already.
        mine.remove(x);assert(!step(2000));                              // And taken off again.
        store.state=Keep::Record::Loaded;
        assert(step(11000) && store.writes==1 && mine.count()==1 && mine.has(z) && !mine.has(x) && store.data.count==1);
        // Taken off and put back on is on.
        Store s2;s2.holds(kept);s2.state=Keep::Record::Unreadable;
        MineList again;Keep k2;k2.load(again,s2.read());
        const auto step2=[&](uint32_t ms){return k2.step(again,ms,[&]{return s2.read();},[&](const MineList::Saved& s){return s2.write(s);});};
        assert(again.add(x) && step2(1000));again.remove(x);assert(!step2(2000));assert(again.add(x) && !step2(3000));
        s2.state=Keep::Record::Loaded;
        assert(step2(11000) && again.count()==2 && again.has(x) && again.has(z));
        assert(!std::memcmp(s2.data.address[0],x,6) && !std::memcmp(s2.data.address[1],z,6));     // And where it was in the kept list.
    }
    {   // A kept list with no room left stays whole: what was added on the screen meanwhile is dropped, and counted.
        Store store;MineList kept;uint8_t a[6]{0x42,0,0,1,0,0};
        for(std::size_t i=0;i<MineList::most;++i){a[5]=static_cast<uint8_t>(i);assert(kept.add(a));}
        store.holds(kept);store.state=Keep::Record::Unreadable;
        MineList mine;Keep keep;keep.load(mine,store.read());
        assert(mine.add(x) && mine.add(y));
        assert(keep.step(mine,1000,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);}) && store.writes==0);
        store.state=Keep::Record::Loaded;
        assert(keep.step(mine,11000,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);}));
        assert(keep.dropped()==2 && mine.full() && !mine.has(x) && !mine.has(y) && store.writes==1 && store.data.count==MineList::most);
        a[5]=0;assert(mine.has(a));a[5]=static_cast<uint8_t>(MineList::most-1);assert(mine.has(a));
    }
    {   // A record of the wrong size or layout is nothing to keep: the list starts empty and the next change replaces it.
        for(int how=0;how<3;++how) {
            Store store;MineList kept;assert(kept.add(x));store.holds(kept);
            if(how==0)store.bytes-=6;else if(how==1)store.data.layout=9;else store.state=Keep::Record::Damaged;
            MineList mine;Keep keep;keep.load(mine,store.read());
            assert(keep.state()==Keep::Record::Damaged && mine.count()==0);
            assert(!keep.step(mine,0,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);}) && store.writes==0);
            assert(mine.add(y) && keep.step(mine,1000,[&]{return store.read();},[&](const MineList::Saved& s){return store.write(s);}));
            assert(store.writes==1 && store.reads==1 && store.data.count==1 && store.data.layout==MineList::layout && !std::memcmp(store.data.address[0],y,6) && keep.loaded());
        }
    }
    {   // A new notice lights a dimmed screen, and only a new one.
        Store store;Board b(store);
        const uint8_t cam[6]{0x02,0x00,0x5E,0,0,4};
        b.run(70000);
        const uint8_t chosen=b.app->brightness();const uint32_t wakes=b.wake.wakes();
        assert(b.app->dimAfterMs()==60000 && chosen>skateboard::BacklightPolicy::dimPercent);
        assert(b.lamp.dimmed(70000) && b.lamp.level(70000,chosen)==skateboard::BacklightPolicy::dimPercent);
        b.network(cam,"BENCH CAM 4");b.run(72000);
        assert(b.told()==1 && b.wake.wakes()==wakes+1 && !b.lamp.dimmed(72000) && b.lamp.level(72000,chosen)==chosen);
        b.run(131000);assert(!b.lamp.dimmed(131000) && b.wake.wakes()==wakes+1);                  // Lit for its minute, the bar long gone.
        b.run(133000);assert(b.lamp.dimmed(133000));
        for(uint32_t ms=136000;ms<=190000;ms+=4000){b.network(cam,"BENCH CAM 4");b.run(ms);}      // Still heard: nothing new, and it stays down.
        assert(b.told()==1 && b.wake.wakes()==wakes+1 && b.lamp.dimmed(190000));
        b.run(311000);b.network(cam,"BENCH CAM 4");b.run(312000);                                 // Told again: lit again.
        assert(b.told()==2 && b.wake.wakes()==wakes+2 && !b.lamp.dimmed(312000));
        alerts::NoticeWake one;assert(!one.step(0) && one.step(3) && !one.step(3) && one.step(4) && one.wakes()==2);
    }
    {   // What a drone says of itself. A node hands over the network and that it broadcasts Remote ID, which was
        // all a node said of it before build 31: told at once, and its page has no more. Its beacon heard whole by the board's own
        // radio adds what it says, as far off and which way from where the handheld followed is.
        Store store;Board b(store);
        b.run(1000);b.position(north,east);b.network(drone,"MADE UP UAS",recon::networkRemoteId);b.run(2000);
        assert(b.told()==1 && b.app->alerts().count()==1);
        b.openFirst();
        assert(b.field("MATCHED")=="ITS BROADCAST" && b.field("FLIGHT").empty() && b.field("DRONE IS").empty() && b.drones->count()==0);
        const auto plain=droneBeacon(drone,false);const auto says=droneBeacon(drone);
        assert(!alerts::droneFrame(plain.data(),plain.size()) && b.drones->count()==0);
        assert(alerts::droneFrame(says.data(),says.size()) && b.drones->count()==1);
        for(std::size_t cut=0;cut<says.size();++cut)alerts::droneFrame(says.data(),cut);          // Cut short anywhere: read as far as it goes, or not at all.
        skateboard::core::RemoteId said;
        assert(b.drones->of(drone,said) && said.placed() && said.pilotPlaced() && !std::strcmp(said.id,"TESTSERIAL0001ABCDEF"));
        b.position(north,east);b.network(drone,"MADE UP UAS",recon::networkRemoteId);b.run(4000);
        assert(b.field("FLIGHT")=="IN THE AIR" && b.field("HEIGHT")=="197 FT" && b.field("SPEED")=="22 MPH");
        assert(b.field("DRONE IS")=="0.7 MI N" && b.field("PILOT IS")=="180 FT E");
        for(std::size_t i=0;i<b.app->alerts().detailModel().count;++i)for(const char* c=b.app->alerts().detailModel().fields[i].value;*c;++c)
            assert(*c!='.' || std::strstr(b.app->alerts().detailModel().fields[i].value," MI "));                          // Never a coordinate.
        // The handheld gone quiet: the drone's facts stay, and how far off it is cannot be said.
        b.run(20000);b.network(drone,"MADE UP UAS",recon::networkRemoteId);b.run(22000);
        assert(b.field("FLIGHT")=="IN THE AIR" && b.field("DRONE IS")=="NO GPS FIX HERE" && b.field("PILOT IS")=="NO GPS FIX HERE");
        // Heard by the board's own radio alone, as with no node or on the meeting channel: the row it makes of the frame tells
        // of the drone (manager_solo.h), once, however often it is heard, and the page has what the drone says.
        {
            Store mine;Board own(mine);own.run(1000);own.position(north,east);
            auto rows=std::make_unique<skateboard::core::BeaconNetwork[]>(lookout::manager::SoloList::most);auto slots=std::make_unique<uint16_t[]>(lookout::manager::SoloList::slots);
            lookout::manager::SoloList list;list.attach(rows.get(),slots.get());const uint8_t self[3]={0xAB,0,1};
            for(uint32_t t=2000;t<=8000;t+=2000) {
                skateboard::core::BeaconNetwork one;assert(lookout::manager::ownRow(says.data(),says.size(),1,-60,false,alerts::droneFrame(says.data(),says.size()),one));list.heard(one);
                assert(list.give(0,self,[&](const uint8_t* f,std::size_t n){assert(own.feed->take(f,n,0));})==1);own.run(t);
            }
            assert(own.told()==1 && own.app->alerts().count()==1);own.openFirst();assert(own.field("MATCHED")=="ITS BROADCAST" && own.field("FLIGHT")=="IN THE AIR");
        }
        // Heard by a node alone, from build 31 on: the node hands on what the drone said, and the page is as if the board had
        // heard it. The frame raises no alert by itself, and none a second time.
        {
            Store its;Board far(its);far.run(1000);far.position(north,east);
            lookout::DroneRelay relay;heardBy=nullptr;static lookout::DroneRelay* at;at=&relay;
            const auto was=skateboard::core::remoteIdHeard();
            skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,std::size_t size){at->heard(address,messages,size,1500);};
            assert(alerts::droneFrame(says.data(),says.size()) && relay.messages()==4);skateboard::core::remoteIdHeard()=was;
            const uint8_t self[3]={0xAB,0,1};uint8_t frame[nl::maxFrame];
            relay.visit(frame,sizeof frame,0,self,2000,[&](const uint8_t* f,std::size_t n){assert(lookout::takeDrone(*far.drones,f,n,2000,lookout::DroneFrom::Node));far.feed->take(f,n,0);return true;});
            far.run(4000);assert(relay.handed()==1 && far.told()==0 && far.app->alerts().count()==0);
            far.position(north,east);far.network(drone,"MADE UP UAS",recon::networkRemoteId);far.run(6000);
            assert(far.told()==1 && far.app->alerts().count()==1);far.openFirst();
            assert(far.field("FLIGHT")=="IN THE AIR" && far.field("DRONE IS")=="0.7 MI N" && far.field("PILOT IS")=="180 FT E");
        }
        // The board as it was: the same frames, and the page has none of it.
        Store other;Board was(other,true,false);
        was.run(1000);was.position(north,east);was.network(drone,"MADE UP UAS",recon::networkRemoteId);was.run(2000);
        heardBy=was.drones.get();assert(alerts::droneFrame(says.data(),says.size()));
        was.openFirst();was.position(north,east);was.network(drone,"MADE UP UAS",recon::networkRemoteId);was.run(4000);
        assert(was.told()==1 && was.field("FLIGHT").empty() && was.field("DRONE IS").empty());
    }
    std::puts("manager alerts: pass");
    return 0;
}
