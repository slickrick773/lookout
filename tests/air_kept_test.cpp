// What the air told, kept on the pages (src/lookout_app.h, src/alerts_app.h, src/air_alerts.h): a flood's row
// stays on ALERTS after the air lets go of it, each flooded network has its own, a new time is new again, its
// bar is as old as its last frame, a frame stamped after the tick's clock does not take it away, and a card left
// open on an alert that has gone never names another. Then what the keeping must not cost: a handheld beside a
// manager is told of a flood only the manager heard as soon as the air here has let go of the last, a page goes
// back with a row to its live key, the row is kept with the store full of live rows less serious than it, and
// two twins keep a name each. Made-up frames, names and addresses throughout.
#include "lookout_app.h"
#include "twin_room.h"
#include "name_watchlist.h"
#include "network_tracker.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace lookout::airalert;
using A=lookout::AlertsApp;using K=lookout::LookoutApp;
using lookout::NetworkTracker;using S=NetworkTracker::Sighting;
namespace recon=lookout::recon;namespace nl=skateboard::core::nodelink;namespace told=lookout::told;
namespace {
const recon::NameWatchEntry names[]={{"BENCH CAM","CAMERA"}};
const recon::Watchlist list{nullptr,0,nullptr,0,names,1};
// The same camera at MED, for a store full of rows less serious than a flood.
const recon::NameWatchEntry warnNames[]={{"BENCH CAM","CAMERA",recon::watchWarn}};
const recon::Watchlist warnList{nullptr,0,nullptr,0,warnNames,1};
void deauth(uint8_t out[36],const uint8_t net[6]) {
    std::memset(out,0,36);out[0]=0xC0;
    for(int i=0;i<6;++i){out[4+i]=0xFF;out[10+i]=0x02;out[16+i]=net[i];}
}
void beacon(uint8_t out[36],const uint8_t sender[6]) {
    std::memset(out,0,36);out[0]=0x80;
    for(int i=0;i<6;++i){out[4+i]=0xFF;out[10+i]=sender[i];out[16+i]=static_cast<uint8_t>(0x02+i);}
}
// One board at the desk: a list of one camera's name, the air, and the pages.
struct Board {
    NetworkTracker networks;WatchedAir air;skateboard::Input input;K* app=nullptr;uint32_t now=1000;
    explicit Board(const recon::Watchlist& list=::list) {
        networks.watch(&list);
        lookout::LookoutFeeds feeds{};feeds.watchlist=&list;feeds.networks=&networks.store();feeds.networkPins=&networks.pins();feeds.air=&air;
        app=new K(input,{480,320},feeds);assert(app->valid());
        K::Power power{};power.battery=100;power.external=true;app->power(power,100);app->tick(100);
    }
    ~Board() {delete app;}
    void tick(uint32_t ms) {now=ms;app->tick(ms);}
    // A run of disconnect frames at one network, a tenth of a second apart, the pages ticking with them.
    void flood(const uint8_t net[6],int frames=40,int signal=-44) {
        uint8_t de[36];deauth(de,net);
        for(int i=0;i<frames;++i){now+=100;air.frame(de,36,static_cast<int8_t>(signal),6,now);app->tick(now);}
    }
    void wait(uint32_t ms,uint32_t step=1000) {for(const uint32_t until=now+ms;now<until;)tick(now+step);}
    void relist() {app->perform(K::BarAlerts);app->perform(K::BarHome);tick(now+100);}
    // So many made-up cameras heard in a pass, all on the list.
    void cameras(int count) {
        std::vector<S> seen(static_cast<std::size_t>(count));
        for(int i=0;i<count;++i)seen[static_cast<std::size_t>(i)]=S{{0x02,0,0x5E,0,static_cast<uint8_t>(i>>8),static_cast<uint8_t>(i)},"BENCH CAM",6,20,1,-40};
        networks.pass(seen.data(),seen.size(),now);
    }
    // A twin of that name told: its locked network and an open copy in two passes, the time a twin is held apart.
    void twin(const char* name,const uint8_t lock[6],const uint8_t open[6]) {
        const Net pass[]={{name,lock,false},{name,open,true}};
        air.networks(pass,2,nullptr,nullptr,now);wait(TwinWatch::holdMs);air.networks(pass,2,nullptr,nullptr,now);tick(now+100);
    }
    // The row ALERTS lists for a word at an address, or none.
    const A::LiveAlert* row(const char* word,const uint8_t address[6]) const {
        for(uint32_t key=0xA1000001u;key<0xA1000008u;++key)
            if(const auto* r=app->alerts().findMatch(key))if(!std::strcmp(r->why,word) && !std::memcmp(r->address,address,6))return r;
        for(uint32_t n=1;n<64;++n)
            if(const auto* r=app->alerts().findMatch(pastKeys|n))if(!std::strcmp(r->why,word) && !std::memcmp(r->address,address,6))return r;
        return nullptr;
    }
};
const uint8_t netA[6]={0x0A,0,0,0,0,1},netB[6]={0x0A,0,0,0,0,2};
// What a manager says on: something the air told it, or an entry of its list, at an address.
nl::Alert toldAir(uint16_t rule,const uint8_t address[6],uint16_t number) {
    nl::Alert a;a.level=rule==told::DeauthFlood?nl::AlertHigh:nl::AlertWarn;a.radio=nl::AlertWifi;a.marks=nl::AlertOffList;a.entry=rule;
    std::memcpy(a.address,address,6);a.signal=-50;a.channel=6;a.number=number;return a;
}
nl::Alert toldCamera(const uint8_t address[6],uint16_t number) {
    nl::Alert a;a.level=nl::AlertHigh;a.radio=nl::AlertWifi;a.entry=1;std::memcpy(a.address,address,6);a.signal=-50;a.channel=6;a.number=number;
    std::snprintf(a.name,sizeof a.name,"BENCH CAM");return a;
}
}
int main() {
    {   // A stamp ahead of the clock is no age; one far behind it is still old (air_alerts.h).
        assert(since(1000,1002)==0 && since(1000,1000)==0 && since(1000,400)==600);
        assert(since(5,0xFFFFFFF0u)==21);                              // The clock went round between the two.
        assert(since(1000,1000+aheadMs)==0 && since(1000,1001+aheadMs)>0x80000000u);
    }
    {   // 3. A frame stamped a moment after the clock the list is asked with: every event is still live.
        Findings f;uint8_t de[36];deauth(de,netA);uint32_t ms=1000;
        for(int i=0;i<40;++i){ms+=100;f.frame(de,36,-44,6,ms);}
        const uint8_t pwn[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAD};uint8_t be[36];beacon(be,pwn);f.frame(be,36,-50,1,ms);
        Findings::Event ev[Findings::maxEvents];
        assert(f.events(ev,Findings::maxEvents,ms)==2);
        assert(f.events(ev,Findings::maxEvents,ms-2)==2);              // Asked with a clock two milliseconds older.
        assert(f.events(ev,Findings::maxEvents,ms+Findings::quietMs)==1 && ev[0].label==pwnagotchiWord);
        assert(f.events(ev,Findings::maxEvents,ms+Findings::listMs)==0);
        // The same in a run: a frame stamped behind the last one is one more of the run, not a fresh one.
        const uint32_t floods=f.floods();f.frame(de,36,-44,6,ms-3);assert(f.floods()==floods);
    }
    {   // 3, on the pages: the frame lands after the tick's clock was read, and the flood stays the band's.
        Board b;b.flood(netA);
        assert(b.row(floodWord,netA) && !std::strcmp(b.app->overviewModel().state,floodWord));
        uint8_t de[36];deauth(de,netA);
        b.air.frame(de,36,-44,6,b.now+102);b.tick(b.now+100);          // Stamped 2 ms after this tick's clock.
        const auto* r=b.row(floodWord,netA);
        assert(r && r->lastSeconds<60 && !std::strcmp(b.app->overviewModel().state,floodWord));
    }
    {   // 1. Kept: the row outlives the air's ten seconds, then its minute, as NOT RECENT.
        Board b;b.flood(netA);
        const auto* r=b.row(floodWord,netA);assert(r && r->key==0xA1000003u && r->evidence==2 && !r->seen);
        b.wait(11000);b.app->perform(K::BarAlerts);b.app->perform(K::BarHome);b.tick(b.now+100);   // The list made again.
        Findings::Event ev[Findings::maxEvents];assert(b.air.events(ev,Findings::maxEvents,b.now)==0);   // The air has let go.
        r=b.row(floodWord,netA);assert(r && r->key==0xA1000003u);
        assert(!std::strcmp(b.app->overviewModel().state,floodWord));  // HOME's band still names it in its first minute.
        b.wait(60000);
        r=b.row(floodWord,netA);assert(r && r->lastSeconds>=A::recentMs/1000);
        // Acknowledged, then flooded again: a new time is new again, in the same row.
        b.app->perform(K::BarAlerts);b.app->perform(K::HomeAck);b.tick(b.now+100);
        r=b.row(floodWord,netA);assert(r && r->seen);
        b.flood(netA);
        r=b.row(floodWord,netA);assert(r && !r->seen && r->lastSeconds<60 && b.app->alerts().count()==1);
        // A second network flooded: a row of its own, and the first stays.
        b.flood(netB);
        const auto* second=b.row(floodWord,netB);r=b.row(floodWord,netA);
        assert(r && second && r!=second && r->key!=second->key && b.app->alerts().count()==2);
        // RADIOS + TOOLS off: what the air told is not listed, kept or not; on again, it is.
        auto off=b.app->settings().values();off.gear=false;b.app->loadSettings(off);b.app->perform(K::BarAlerts);b.tick(b.now+100);
        assert(!b.row(floodWord,netA) && !b.row(floodWord,netB) && b.app->alerts().count()==0);
        off.gear=true;b.app->loadSettings(off);b.app->perform(K::BarAlerts);b.tick(b.now+100);
        assert(b.row(floodWord,netA) && b.row(floodWord,netB));
    }
    {   // 1. More flooded networks than the air has places: each keeps its row, and no two rows one key.
        Board b;uint32_t keys[6];
        for(uint8_t n=0;n<6;++n){const uint8_t net[6]={0x0A,0,0,0,1,n};b.flood(net);b.wait(12000);}
        for(uint8_t n=0;n<6;++n) {
            const uint8_t net[6]={0x0A,0,0,0,1,n};const auto* r=b.row(floodWord,net);
            assert(r);keys[n]=r->key;
            for(uint8_t m=0;m<n;++m)assert(keys[m]!=keys[n]);
        }
        assert(b.app->alerts().count()==6);
        // A page open on one whose place is then given to another network stays that one's.
        const uint8_t open[6]={0x0A,0,0,0,1,2};const auto* r=b.row(floodWord,open);assert(r);
        const uint32_t was=r->key;b.app->perform(K::BarAlerts);b.app->alerts().openMatch(*r);
        const uint8_t next[6]={0x0A,0,0,0,1,9};b.flood(next);
        r=b.row(floodWord,open);assert(r && b.row(floodWord,next));
        assert(r->key!=was && (r->key&0xFF800000u)==pastKeys && b.app->alerts().focusKey()==r->key);
    }
    {   // 1. A Pwnagotchi is kept past its minute too.
        Board b;const uint8_t pwn[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAD};uint8_t be[36];beacon(be,pwn);
        b.air.frame(be,36,-50,1,b.now+=100);b.tick(b.now);
        assert(b.row(pwnagotchiWord,pwn));
        b.wait(70000);
        const auto* r=b.row(pwnagotchiWord,pwn);assert(r && r->evidence==1 && r->lastSeconds>=60);
    }
    {   // 4. The bar off HOME: HIGH ALERT while the flood runs, not NOT RECENT.
        Board b;b.app->perform(K::BarNearby);b.flood(netA);
        assert(b.app->bannerShown() && !std::strcmp(b.app->notices().front().title,floodWord));
        assert(!std::strcmp(b.app->bannerSays(),"HIGH ALERT"));
        // And the bar still opens the flood's page once the air has let go of it.
        Board c;c.networks.pass(nullptr,0,c.now);
        const S cam{{0x02,0,0x5E,0,0,7},"BENCH CAM",6,20,1,-40};c.networks.pass(&cam,1,c.now+=100);c.tick(c.now);   // Its notice goes in front.
        c.app->perform(K::BarNearby);c.flood(netA);c.wait(10500,500);
        while(c.app->bannerShown() && std::strcmp(c.app->notices().front().title,floodWord))c.tick(c.now+500);
        Findings::Event ev[Findings::maxEvents];assert(c.app->bannerShown() && c.air.events(ev,Findings::maxEvents,c.now)==0);
        assert(!std::strncmp(c.app->bannerSays(),"LAST HEARD",10) || !std::strcmp(c.app->bannerSays(),"HIGH ALERT"));
        c.app->perform(K::OpenNoticeMatch);
        assert(c.app->child()==K::Alerts && c.app->alerts().focusKey()==0xA1000003u);
    }
    {   // 2. A card open on an alert that leaves the list never takes the words of the one now in its place.
        skateboard::Input input;A page(input,skateboard::navBarContent({480,320}));
        A::LiveAlert two[2]{};
        two[0].key=0xA1000003u;two[0].kind=floodWord;std::strcpy(two[0].name,"DEAUTH FLOOD");std::strcpy(two[0].why,"DEAUTH FLOOD");
        two[0].evidence=2;two[0].raised=1;two[0].heardAtMs=1000;two[0].signal=-44;two[0].matched=A::ByAir;two[0].address[0]=0x0A;
        two[1].key=0x80000001u;two[1].kind="BLE";std::strcpy(two[1].name,"UNNAMED");std::strcpy(two[1].why,"MADE UP TAG");
        two[1].evidence=2;two[1].raised=1;two[1].heardAtMs=1000;two[1].signal=-50;two[1].ble=true;two[1].address[0]=0x02;
        page.live(two,2);page.openMatch(two[0]);
        assert(!std::strcmp(page.cardModel().name,"DEAUTH FLOOD"));
        page.live(two+1,1);                                            // The flood has left; the tag is in its place.
        assert(std::strcmp(page.cardModel().name,"MADE UP TAG"));
        assert(!std::strcmp(page.cardModel().name,"DEAUTH FLOOD") && !std::strcmp(page.cardModel().extra,"NO LONGER HEARD"));
        assert(!page.cardModel().footer[1].action);                    // Nothing to find or acknowledge.
        // With nothing remembered of it, the card says nothing rather than a neighbour's words.
        page.live(two,2);page.openMatch(two[0]);page.live(nullptr,0);
        assert(!std::strcmp(page.cardModel().name,"DEAUTH FLOOD"));
    }
    {   // 5. Beside a manager. A flood it tells at a network this board heard flooded is refused for as long
        // as a manager's nodes may go on telling of the one this board heard: a minute from its last frame here, not the ten seconds
        // the air lists it, nor the two minutes the row is kept.
        for(const uint32_t gap:{5000u,15000u,60000u,110000u}) {
            Board b;b.flood(netA);b.wait(gap);const uint32_t before=b.app->alertsTold();
            const bool taken=b.app->managerTold(toldAir(told::DeauthFlood,netA,5),0,b.now);b.tick(b.now+100);
            assert(taken==(gap>=Findings::handedQuietMs) && b.app->alertsTold()==before+(taken?1:0));
            // One row for the one flood: this board's own while it is the later hearing, else the manager's.
            assert(b.app->alerts().count()==1 && (b.row(floodWord,netA)!=nullptr)==!taken);
            assert((b.app->alerts().findMatch(told::keySpace|5)!=nullptr)==taken);
        }
        // A Pwnagotchi's minute likewise.
        const uint8_t pwn[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAD};uint8_t be[36];beacon(be,pwn);
        for(const uint32_t gap:{30000u,70000u}) {
            Board b;b.air.frame(be,36,-50,1,b.now+=100);b.tick(b.now);b.wait(gap);
            assert(b.app->managerTold(toldAir(told::Pwnagotchi,pwn,5),0,b.now)==(gap>=Findings::listMs));
        }
        // A camera the manager matched at the flooded network's address is another thing: taken with the flood
        // kept, and with it running. The same flood told back is not.
        Board b;b.flood(netA);
        assert(!b.app->managerTold(toldAir(told::DeauthFlood,netA,6),0,b.now));
        assert(b.app->managerTold(toldCamera(netA,7),b.app->listSum(),b.now));
        Board c;c.flood(netA);c.wait(30000);
        assert(c.app->managerTold(toldCamera(netA,7),c.app->listSum(),c.now));
        // And a list's row heard here still stands for its address the two minutes it did.
        Board d;d.networks.pass(nullptr,0,d.now);const S cam{{0x0A,0,0,0,0,1},"BENCH CAM",6,20,1,-40};
        d.networks.pass(&cam,1,d.now+=100);d.tick(d.now);d.wait(30000);
        assert(!d.app->managerTold(toldCamera(netA,8),d.app->listSum(),d.now));
    }
    {   // 6. A page open on a kept row under a past key goes back with it when its network is heard again.
        Board b;uint8_t n[5][6];
        for(uint8_t i=0;i<5;++i){const uint8_t net[6]={0x0A,0,0,0,7,i};std::memcpy(n[i],net,6);b.flood(net);b.wait(12000);}
        const auto* r=b.row(floodWord,n[0]);assert(r && (r->key&0xFF800000u)==pastKeys);   // Its place went to the fifth.
        const uint32_t past=r->key;b.app->perform(K::BarAlerts);b.app->alerts().openMatch(*r);
        assert(b.app->alerts().focusKey()==past);
        b.flood(n[0]);                                                 // Heard again, in whatever place is free.
        r=b.row(floodWord,n[0]);assert(r && keyed(r->key) && (r->key&0xFF800000u)!=pastKeys && !b.app->alerts().findMatch(past));
        assert(b.app->alerts().focusKey()==r->key && b.app->alerts().page()==A::Alert);
        assert(std::strcmp(b.app->alerts().cardModel().extra,"NO LONGER HEARD") && !std::strcmp(b.app->alerts().cardModel().name,floodWord));
        assert(b.app->alerts().count()==5);                            // Still one row for each network.
    }
    {   // 7. The kept store full of rows heard this pass, each less serious than a flood: the flood is kept, in
        // the place of one of them, and none of them takes it back at a later list.
        for(const int live:{127,128,300}) {
            Board b(warnList);b.cameras(live);b.tick(b.now+=100);
            uint8_t de[36];deauth(de,netA);
            for(int k=0;k<40;++k){if(k%10==0)b.cameras(live);b.now+=100;b.air.frame(de,36,-44,6,b.now);b.app->tick(b.now);}
            const auto* r=b.row(floodWord,netA);assert(r && r->evidence==2);
            int med=0;for(uint32_t key=1;key<=512;++key)if(const auto* c=b.app->alerts().findMatch(key))med+=c->evidence==1;
            assert(med==live);                                         // Every camera is a MED row, live on the list.
            for(int k=0;k<75;++k){b.cameras(live);b.tick(b.now+1000);}
            Findings::Event ev[Findings::maxEvents];assert(b.air.events(ev,Findings::maxEvents,b.now)==0);
            b.app->perform(K::BarAlerts);b.tick(b.now+100);
            r=b.row(floodWord,netA);assert(r && r->lastSeconds>=60 && b.app->alerts().count()==std::size_t(live)+1);
        }
    }
    {   // 8. Two twins, each with its network's name on its page: the first's goes with its row to the past key.
        Board b;const uint8_t lockA[6]={6,0,0,0,0,1},openA[6]={2,0,0,0,0,2},lockB[6]={6,0,0,0,0,3},openB[6]={2,0,0,0,0,4};
        b.twin("MADE UP ALPHA NETWORK",lockA,openA);
        const auto* r=b.row(twinWord,openA);assert(r && r->key==0xA1000002u);
        b.wait(Findings::listMs+5000);b.twin("MADE UP BETA NETWORK",lockB,openB);
        const auto* second=b.row(twinWord,openB);r=b.row(twinWord,openA);
        assert(second && second->key==0xA1000002u && r && (r->key&0xFF800000u)==pastKeys);
        b.app->perform(K::BarAlerts);b.app->alerts().openMatch(*r);
        assert(!std::strcmp(b.app->alerts().cardModel().named,"MADE UP ALPHA NETWORK"));
        b.app->alerts().openMatch(*b.row(twinWord,openB));
        assert(!std::strcmp(b.app->alerts().cardModel().named,"MADE UP BETA NETWORK"));
    }
    {   // 9. What a manager told is left out once this board has heard the same thing since, wherever the two
        // stand in the kept store: here the manager's was kept first.
        Board b;assert(b.app->managerTold(toldAir(told::DeauthFlood,netA,5),0,b.now));b.tick(b.now+100);
        assert(b.app->alerts().count()==1 && b.app->alerts().findMatch(told::keySpace|5));
        b.wait(2000);b.flood(netA);b.wait(11000);b.relist();
        Findings::Event ev[Findings::maxEvents];assert(b.air.events(ev,Findings::maxEvents,b.now)==0);   // Both are only kept now.
        const auto* r=b.row(floodWord,netA);
        assert(r && !r->relayed && b.app->alerts().count()==1 && !b.app->alerts().findMatch(told::keySpace|5));
    }
    {   // 4, each half of the bar's age alone. Kept and not on the page's list (OLD HIGH lists nothing recent):
        // the bar still knows the flood is running.
        Board b;b.app->perform(K::OldHighHistory);b.flood(netA);
        assert(!b.row(floodWord,netA) && b.app->bannerShown() && !std::strcmp(b.app->notices().front().title,floodWord));
        assert(!std::strcmp(b.app->bannerSays(),"HIGH ALERT"));
        // Listed and not kept (the store full of live rows more serious than it): the bar reads the list's row.
        const uint8_t pwn[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAD};uint8_t be[36];beacon(be,pwn);
        Board c;c.app->perform(K::BarNearby);c.cameras(128);c.tick(c.now+=100);
        for(int k=0;k<12;++k){c.cameras(128);c.tick(c.now+1000);}     // The cameras' own bar has its time and goes.
        for(int k=0;k<20 && (!c.app->bannerShown() || std::strcmp(c.app->notices().front().title,pwnagotchiWord));++k)
            {c.cameras(128);c.air.frame(be,36,-50,1,c.now+500);c.tick(c.now+500);}
        assert(c.app->bannerShown() && !std::strcmp(c.app->notices().front().title,pwnagotchiWord));
        assert(!std::strcmp(c.app->bannerSays(),"MED ALERT"));
        c.wait(Findings::listMs+5000);c.relist();assert(!c.row(pwnagotchiWord,pwn));   // It was indeed not kept.
    }
    {   // 10. One flood, this board's hearing and then a manager's: one row, and an acknowledgement holds. The
        // manager's number is this board's own count of its floods the first time round, and another the second.
        for(const uint16_t number:{uint16_t(1),uint16_t(7)}) {
            Board b;b.flood(netA);b.relist();b.app->perform(K::HomeAck);b.relist();
            const auto* r=b.row(floodWord,netA);assert(r && r->seen && r->raised==1 && b.app->alerts().unseen()==0);
            b.wait(15000);const uint32_t before=b.app->alertsTold();
            assert(!b.app->managerTold(toldAir(told::DeauthFlood,netA,number),0,b.now));   // Within the minute: the one told here.
            // A node's word of a run is no manager's telling, whichever board it reaches (told::RunLevel).
            lookout::airalert::Passing::Run run{};std::memcpy(run.address,netB,6);run.number=9;run.heardAtMs=b.now;
            assert(!b.app->managerTold(told::fromRun(run,b.now),0,b.now) && !b.app->managerTold(told::fromRun(run,b.now,told::Pwnagotchi),0,b.now));
            b.wait(50000);
            assert(b.app->managerTold(toldAir(told::DeauthFlood,netA,number),0,b.now));b.relist();
            // A new time: told once, and new again though this board's own row of it was acknowledged.
            r=b.app->alerts().findMatch(told::keySpace|number);
            assert(r && r->relayed && !r->seen && b.app->alertsTold()==before+1);
            assert(b.app->alerts().count()==1 && b.app->alerts().unseen()==1 && !b.row(floodWord,netA));
            b.app->perform(K::HomeAck);b.relist();assert(b.app->alerts().unseen()==0);
            b.wait(3000);b.relist();                                   // And it holds at the lists made after.
            assert(b.app->alerts().count()==1 && b.app->alerts().unseen()==0);
            // The manager's next time there is new again, told once more, in the one row.
            assert(b.app->managerTold(toldAir(told::DeauthFlood,netA,uint16_t(number+1)),0,b.now));b.relist();
            assert(b.app->alerts().count()==1 && b.app->alerts().unseen()==1 && b.app->alertsTold()==before+2);
            b.app->perform(K::HomeAck);b.relist();assert(b.app->alerts().unseen()==0);
            // Heard here again: the row is this board's once more, and new.
            b.flood(netA);r=b.row(floodWord,netA);
            assert(r && !r->relayed && !r->seen && r->raised==2 && b.app->alerts().count()==1 && !b.app->alerts().findMatch(told::keySpace|(number+1)));
        }
    }
    {   // 11. What a manager told is kept whatever else is: the store full of 128 HIGH rows, then a MED it tells.
        // Said aloud, so its notice must open it and ALERTS must list it; the longest unheard HIGH row made way.
        Board b;
        for(int i=0;i<128;++i){const uint8_t n[6]={0x0A,0,0,1,0,uint8_t(i)};assert(b.app->managerTold(toldAir(told::DeauthFlood,n,uint16_t(10+i)),0,b.now));b.tick(b.now+200);}
        b.relist();assert(b.app->alerts().count()==128);
        b.app->perform(K::HomeAck);b.relist();                         // Their notices are read with them.
        while(b.app->alertShowing())b.tick(b.now+500);
        const uint8_t pwn[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAD};const uint32_t warns=b.app->warnsTold();
        assert(b.app->managerTold(toldAir(told::Pwnagotchi,pwn,200),0,b.now) && b.app->warnsTold()==warns+1);b.tick(b.now+100);
        assert(b.app->alertShowing() && !std::strcmp(b.app->notices().front().title,pwnagotchiWord));
        const auto* r=b.app->alerts().findMatch(told::keySpace|200);
        assert(r && r->evidence==1 && b.app->alerts().count()==128);
        assert(!b.app->alerts().findMatch(told::keySpace|10) && b.app->alerts().findMatch(told::keySpace|11));
        b.app->perform(K::OpenNoticeMatch);
        assert(b.app->child()==K::Alerts && b.app->alerts().focusKey()==(told::keySpace|200));
    }
    std::puts("air kept: ok");
}
