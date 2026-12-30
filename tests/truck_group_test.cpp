// SAMSARA and MOTIVE told a pack at a time, each in its own packs (src/truck_group.h): the rule by itself, then through the pages of one board and of
// two. Made-up names and locally administered addresses throughout.
#include "ble_watchlist.h"
#include "device_tracker.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include "told_alerts.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
namespace recon=lookout::recon;namespace nl=skateboard::core::nodelink;namespace told=lookout::told;namespace trucks=lookout::trucks;
using K=lookout::LookoutApp;using A=lookout::AlertsApp;using G=trucks::TruckGroup;using N=G::News;
using S=lookout::NetworkTracker::Sighting;
namespace {
constexpr uint32_t minute=60000,hour=60*minute;
struct At {uint8_t a[6];explicit At(unsigned n):a{0x02,0x00,0x5E,uint8_t(n>>16),uint8_t(n>>8),uint8_t(n)} {}};
void alone(uint32_t base) {
    G g;const auto t=[&](uint32_t ms){return uint32_t(base+ms);};
    // The first, then thirteen more of it, each counted once however often it is heard or by which radio.
    assert(!g.open() && g.heard(At(1).a,t(0),true)==N::First);g.told();
    for(unsigned n=2;n<=14;++n)assert(g.heard(At(n).a,t(n*1000),true)==N::Joined);
    assert(g.count(g.now())==14 && g.heard(At(3).a,t(20000),true)==N::None && g.heard(At(3).a,t(21000),false)==N::None && g.count(g.now())==14);
    // Acknowledged holds as more join.
    g.see(g.now(),true);assert(g.heard(At(15).a,t(30000),true)==N::Joined && g.seen(g.now()) && g.count(g.now())==15);
    // The stay: ten minutes on and heard again then, not before, whatever its gaps; not one merely still in the table.
    for(uint32_t s=70;s<600;s+=70){assert(g.heard(At(1).a,t(s*1000),false)==N::None && !g.due(At(1).a));}
    g.heard(At(5).a,t(5000),false);assert(!g.due(At(5).a) && !g.due(At(99).a));
    g.tick(t(10*minute-1));assert(g.open());g.tick(t(10*minute));assert(!g.open());
    // Away for more than two minutes and raised anew, it has stayed all the same: that is told, and begins no pack.
    assert(g.heard(At(1).a,t(690000),true)==N::None && !g.open() && g.due(At(1).a) && g.due(At(1).a));   // It waits its turn until it is said.
    g.stays(At(1).a);assert(!g.due(At(1).a) && g.stayed(At(1).a) && g.stayNumber(At(1).a)==1 && g.count(g.now())==14 && g.seen(g.now()));
    assert(g.heard(At(1).a,t(13*minute),true)==N::None && !g.due(At(1).a) && g.stayed(At(1).a) && !g.open());      // Once is enough.
    // A row left in the table opens nothing. The next to come alerts, new, and those after it are its.
    const uint8_t first=g.now();const uint32_t next=t(14*minute);
    assert(g.heard(At(2).a,t(2000),false)==N::None && !g.open() && g.opens()==1);
    assert(g.heard(At(40).a,next,true)==N::First && g.now()!=first && g.opens()==2 && g.count(g.now())==1 && g.count(first)==14 && !g.seen(g.now()) && g.seen(first));
    assert(g.heard(At(2).a,t(2000),false)==N::None && g.line(At(2).a,next)==first && g.line(At(40).a,next)==g.now());
    // Never said (a worse one was told in that moment): the next one that comes is told, and the ten minutes are its.
    assert(g.heard(At(41).a,next+minute,true)==N::First);g.told();
    g.tick(next+10*minute);assert(g.open());assert(g.heard(At(42).a,next+10*minute,true)==N::Joined);
    // Away, and back inside its ten minutes but in the next pack's: it comes into that one, and is on one line only.
    G c;c.heard(At(1).a,t(0),true);c.told();c.heard(At(2).a,t(9*minute),true);c.tick(t(10*minute));const uint8_t was=c.now();
    assert(c.heard(At(3).a,t(11*minute),true)==N::First);c.told();
    assert(c.heard(At(2).a,t(12*minute),true)==N::Joined && c.line(At(2).a,0)==c.now() && c.count(c.now())==2 && c.count(was)==1);
    // Not away, only raised by another of the radios: it begins nothing.
    c.tick(t(21*minute));assert(!c.open());c.heard(At(9).a,t(21*minute),false);
    G d;d.heard(At(1).a,t(0),true);d.told();d.heard(At(2).a,t(9*minute+50000),true);d.tick(t(10*minute));
    assert(d.heard(At(2).a,t(10*minute+5000),true)==N::None && !d.open() && d.opens()==1);
    // Six packs have a line each, and those before them one more, acknowledged only if all of it was.
    G p;for(unsigned n=0;n<9;++n) {
        const uint32_t at=t(n*11*minute);p.tick(at);
        assert(p.heard(At(200+2*n).a,at,true)==N::First);p.told();assert(p.heard(At(201+2*n).a,at,true)==N::Joined);
        if(n!=1)p.see(p.now(),true);
        assert(p.pack(p.now())==n+1);
    }
    assert(p.count(G::Older)==6 && !p.seen(G::Older) && p.pack(G::Older)==0 && p.line(At(200).a,t(0))==G::Older && p.line(At(206).a,t(0))!=G::Older);
    {unsigned total=0;for(uint8_t l=1;l<G::Older;++l){total+=p.count(l);assert(p.seen(l));}assert(total==12);}
    p.see(G::Older,true);assert(p.seen(G::Older) && !p.seen(0) && !p.count(0));
    // One that stayed, heard once more within the hour: the one stay, and no new pack. After an hour it is a new truck.
    G k;k.heard(At(1).a,t(0),true);k.told();k.heard(At(1).a,t(10*minute),false);assert(k.due(At(1).a));k.stays(At(1).a);k.tick(t(30*minute));
    G near=k;assert(near.heard(At(1).a,t(70*minute-1000),true)==N::None && near.stayed(At(1).a) && near.opens()==1);
    assert(k.heard(At(1).a,t(80*minute),true)==N::First && !k.stayed(At(1).a) && k.opens()==2 && !k.due(At(1).a) && k.count(k.now())==1);k.told();
    k.heard(At(1).a,t(90*minute),false);assert(k.due(At(1).a));k.stays(At(1).a);assert(k.stayNumber(At(1).a)==2);
    k.heard(At(2).a,t(90*minute),true);
    // What is to be said waits; TELL ME's quiet is for good; and a stay forgotten with its truck does not lend its number to the next.
    assert(!k.next());k.say(At(1).a);assert(k.next() && !std::memcmp(k.next(),At(1).a,6));k.said(At(1).a);assert(!k.next());
    k.say(At(1).a);k.hushAll();assert(!k.next());
    k.hush(At(2).a);k.stays(At(2).a);k.say(At(2).a);assert(!k.next() && k.stayNumber(At(2).a)==3);
    k.leave(At(1).a);k.heard(At(1).a,t(91*minute),true);k.stays(At(1).a);assert(k.stayNumber(At(1).a)==4);
    // The holder's own leaves it, and with nobody in it there is no group.
    G own;assert(own.heard(At(1).a,t(0),true)==N::First);own.told();own.leave(At(1).a);
    assert(!own.open() && own.count(own.now())==0 && own.heard(At(2).a,t(9),true)==N::First);
    // What a manager tells: into the group there is, or the first of one. Told again ten minutes on, it has stayed.
    G r;assert(r.relayed(At(1).a,t(0))==N::First);r.told();
    assert(r.relayed(At(2).a,t(1000))==N::Joined && r.heard(At(2).a,t(2000),true)==N::None && r.count(r.now())==2);
    assert(r.relayed(At(1).a,t(4*minute))==N::None && r.relayed(At(1).a,t(10*minute-2000))==N::Stay && r.relayed(At(1).a,t(14*minute))==N::None && r.count(r.now())==1);
    assert(!r.due(At(1).a));
    // Told by the manager, hours later heard by this board, and told again in the same moment: one alert, and no stay.
    G two;two.relayed(At(1).a,t(0));two.told();two.tick(t(2*hour));
    assert(two.heard(At(1).a,t(2*hour),true)==N::First);two.told();assert(two.relayed(At(1).a,t(2*hour+5000))==N::None && !two.due(At(1).a));
    // Heard here at first, and at fifteen minutes by both: it has stayed, told once.
    G both;both.heard(At(1).a,t(0),true);both.told();both.tick(t(15*minute));
    assert(both.relayed(At(1).a,t(15*minute))==N::Stay && both.heard(At(1).a,t(15*minute+4000),true)==N::None && !both.due(At(1).a) && both.opens()==1);
    // More than there is room for: the longest unheard is forgotten, the count goes on, and none is counted at every table.
    G f;for(unsigned n=0;n<G::most+50;++n){f.heard(At(n).a,t(n),true);f.told();}
    assert(f.count(f.now())==G::most+50);
    for(int pass=0;pass<3;++pass)for(unsigned n=0;n<G::most+50;++n)f.heard(At(n).a,t(n),false);
    assert(f.count(f.now())==G::most+50);
    // One that stayed, and comes back when the clock has gone half round: told as a new one.
    G weeks;weeks.heard(At(1).a,t(0),true);weeks.told();weeks.heard(At(1).a,t(10*minute),false);weeks.stays(At(1).a);
    for(uint32_t d=1;d<26;++d){weeks.tick(t(d*24*hour));weeks.heard(At(100+d).a,t(d*24*hour),true);weeks.told();}
    weeks.tick(t(26*24*hour));assert(weeks.heard(At(1).a,t(26*24*hour),true)==N::First);
    // A board left on for days, with all the room gone to trucks that once stayed: new ones have their stay all the same.
    G days;for(unsigned n=0;n<G::most;++n){days.heard(At(n).a,t(n),true);days.told();days.stays(At(n).a);}
    days.tick(t(24*hour));
    for(uint32_t s=0;s<=600;s+=10)for(unsigned n=0;n<2;++n){days.heard(At(1000+n).a,t(24*hour+s*1000+n),!s);days.told();}
    assert(days.due(At(1000).a) && days.due(At(1001).a));
}

const recon::WatchEntry makers[]={{{0x02,0x00,0x5E},"SAMSARA",24,recon::watchAlert},{{0x02,0x00,0x5F},"AXON",24,recon::watchAlert},{{0x02,0x00,0x60},"NETRADYNE",24,recon::watchAlert},
                                 {{0x02,0x00,0x62},"A MED",24,recon::watchWarn},{{0x02,0x00,0x63},"MOTIVE",24,recon::watchAlert}};
const recon::BleWatchEntry signs[]={{recon::noCompany,"","MOTIVE",recon::watchAlert,0xFC70}};
const recon::NameWatchEntry names[]={{"MADE UP DASH","DASH CAM"}};
const recon::Watchlist list{makers,5,signs,1,names,1};
const uint8_t families[]={lookout::family::Cameras,lookout::family::Cameras,lookout::family::Cameras,lookout::family::Cameras,lookout::family::Cameras,lookout::family::Cameras,lookout::family::Cameras};
S truck(unsigned n,int dbm=-60,uint8_t maker=0x5E,const char* name="") {return S{{0x02,0x00,maker,0x10,uint8_t(n>>8),uint8_t(n)},name,6,20,1,int8_t(dbm)};}
struct Board {
    lookout::NetworkTracker wifi;lookout::DeviceTracker ble;skateboard::Input input;K* app=nullptr;uint32_t base,now=0;
    std::vector<nl::Alert> saidOn;std::vector<std::string> posted;uint32_t seen=0,passes=0;
    explicit Board(uint32_t from=0,bool manages=false,skateboard::Size size={480,320}):base(from) {
        for(auto* one:{&wifi})one->watch(&list),one->alertAgainAfter(2);
        ble.watch(&list);ble.alertAgainAfter(2);
        lookout::LookoutFeeds feeds{};feeds.watchlist=&list;feeds.networks=&wifi.store();feeds.networkPins=&wifi.pins();
        feeds.devices=&ble.store();feeds.devicePins=&ble.pins();feeds.families=families;feeds.familyCount=7;
        app=new K(input,size,feeds);assert(app->valid());
        K::Power power{};power.battery=100;power.external=true;app->power(power,at(0));app->tick(at(0));
        if(manages)app->onTold([](void* self,const nl::Alert& a){static_cast<Board*>(self)->saidOn.push_back(a);},this);
    }
    ~Board() {delete app;}
    uint32_t at(uint32_t ms) const {return base+ms;}
    void note() {
        while(seen<app->notices().posted()) {              // Each as it comes: a bar clears itself.
            auto q=app->notices();for(uint32_t n=app->notices().posted()-uint32_t(q.size());n<seen;++n)q.pop();
            if(q.empty()){seen=app->notices().posted();break;}
            posted.push_back(std::string(q.front().title)+"|"+q.front().message);++seen;
        }
    }
    void tick(uint32_t ms) {now=ms;app->tick(at(ms));note();}
    void hear(uint32_t ms,const std::vector<S>& heard) {assert(wifi.pass(heard.data(),heard.size(),at(ms)));tick(ms);}
    bool took(const nl::Alert& a,uint32_t ms) {tick(ms);const bool f=app->managerTold(a,app->listSum(),at(ms));note();app->tick(at(ms));note();return f;}
    int notices(const std::string& what) const {int c=0;for(const auto& p:posted)c+=p==what;return c;}
    // The rows ALERTS lists, as they are called.
    std::vector<std::string> rows() const {
        std::vector<std::string> out;char title[A::titleRoom];
        for(std::size_t i=0;const auto* a=app->alerts().listed(i);++i)out.push_back(A::titled(title,*a));
        return out;
    }
    const A::LiveAlert* row(const uint8_t address[6]) const {
        const auto lease=wifi.store().acquire();
        for(std::size_t i=0;i<lease->count;++i)if(!std::memcmp(lease->rows[i].bssid,address,6))return app->alerts().findMatch(lease->rows[i].id);
        return nullptr;
    }
    const char* high() const {return app->overviewModel().counts[0].figure;}
};
using Rows=std::vector<std::string>;
std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
nl::Alert telling(const S& s,uint16_t number) {
    nl::Alert a;a.number=number;a.level=nl::AlertHigh;a.radio=nl::AlertWifi;a.entry=1;std::memcpy(a.address,s.bssid,6);a.signal=s.signal;a.channel=s.channel;return a;
}

// Two makers on one road, by the rule alone: packs, times, counts and what is acknowledged are each maker's own.
void apart(uint32_t base) {
    G g;const auto t=[&](uint32_t ms){return uint32_t(base+ms);};
    assert(g.heard(At(1).a,t(0),true,0)==N::First);g.told(0);
    assert(g.heard(At(101).a,t(4*minute),true,1)==N::First && g.now(0)!=g.now(1));g.told(1);
    assert(g.heard(At(2).a,t(5*minute),true,0)==N::Joined && g.heard(At(102).a,t(5*minute),true,1)==N::Joined);
    assert(g.count(g.now(0))==2 && g.count(g.now(1))==2 && g.opens()==2);
    g.see(g.now(0),true);assert(g.seen(g.now(0)) && !g.seen(g.now(1)));
    // The first maker's ten minutes end, and the other's go on.
    g.tick(t(10*minute));assert(!g.open(0) && g.open(1));
    assert(g.heard(At(103).a,t(11*minute),true,1)==N::Joined && g.heard(At(3).a,t(11*minute),true,0)==N::First);g.told(0);
    g.tick(t(14*minute));assert(g.open(0) && !g.open(1));
    // The holder's own, alone in its pack, ends that pack and not the other maker's.
    G own;own.heard(At(1).a,t(0),true,0);own.told(0);own.heard(At(101).a,t(0),true,1);own.told(1);own.leave(At(101).a);
    assert(own.open(0) && !own.open(1) && own.count(own.now(0))==1 && own.heard(At(102).a,t(9),true,1)==N::First);
    // Older packs are one line for each maker, and nothing is lost between them.
    G p;for(unsigned n=0;n<10;++n) {
        const uint32_t at=t(n*11*minute);const uint8_t who=n&1;p.tick(at);
        assert(p.heard(At(200+100*who+n).a,at,true,who)==N::First);p.told(who);p.heard(At(250+100*who+n).a,at,true,who);if(who)p.see(p.now(who),true);
    }
    assert(p.count(G::Older)==4 && p.count(G::Older+1)==4 && !p.seen(G::Older) && p.seen(G::Older+1) && !p.pack(G::Older+1));
    assert(p.line(At(200).a,t(0),0)==G::Older && p.line(At(301).a,t(0),1)==G::Older+1);
    p.see(G::Older,true);unsigned total=0;for(uint8_t l=1;l<G::lines;++l)total+=p.count(l);assert(total==20 && p.seen(G::Older));
}
// And through the pages: one notice and one line for each, by an address or by Bluetooth, and by a manager's telling.
void twoMakers(uint32_t base) {
    auto* b=new Board(base);
    for(unsigned n=1;n<=5;++n)b->hear(n*2000,{truck(n)});
    for(unsigned n=1;n<=3;++n)b->hear(10000+n*2000,{truck(n,-60,0x63)});
    assert(b->posted==(Rows{"SAMSARA|HIGH ALERT","MOTIVE|HIGH ALERT"}) && b->app->alertsTold()==2 && b->app->alerts().unseen()==2);
    {auto r=b->rows();std::sort(r.begin(),r.end());assert(r==(Rows{"MOTIVE x3","SAMSARA x5"}));}
    lookout::DeviceTracker::Sighting radio{{0xC2,0,0,0,0,7},"",true,recon::noCompany,-55};radio.service=0xFC70;
    b->tick(18000);assert(b->ble.pass(&radio,1,b->at(18000)));b->tick(18000);b->tick(18500);
    assert(b->posted.size()==2 && b->app->alerts().unseen()==2);
    {auto r=b->rows();std::sort(r.begin(),r.end());assert(r==(Rows{"MOTIVE x4","SAMSARA x5"}));}
    // One of each new in one table, ten minutes on: a bar for each, and those after them join.
    b->hear(15*minute,{truck(50),truck(50,-60,0x63)});assert(b->posted.size()==4);
    b->hear(15*minute+20000,{truck(51)});b->hear(15*minute+40000,{truck(51,-60,0x63)});
    assert(b->posted.size()==4 && b->app->alertsTold()==4 && b->notices("SAMSARA|HIGH ALERT")==2 && b->notices("MOTIVE|HIGH ALERT")==2);
    delete b;
    auto* c=new Board(base);auto one=telling(truck(1,-60,0x63),1);one.entry=5;auto two=telling(truck(2,-60,0x63),3);two.entry=5;
    assert(c->took(telling(truck(1),2),1000) && c->took(one,2000) && c->took(two,3000));
    assert(c->posted==(Rows{"SAMSARA|HIGH ALERT","MOTIVE|HIGH ALERT"}));
    {auto r=c->rows();std::sort(r.begin(),r.end());assert(r==(Rows{"MOTIVE x2","SAMSARA"}));}
    delete c;
    // Both first in one table and then only those two, in either order: neither is left untold for its ten minutes.
    for(int order=0;order<2;++order) {
        auto* d=new Board(base);const S one=truck(1),other=truck(1,-60,0x63);
        for(uint32_t s=1;s<540;s+=2)d->hear(s*1000,order?std::vector<S>{other,one}:std::vector<S>{one,other});
        assert(d->posted.size()==2 && d->notices("SAMSARA|HIGH ALERT")==1 && d->notices("MOTIVE|HIGH ALERT")==1);delete d;
        // Beside police gear in one table it is that which is told, and each maker's next truck after it.
        auto* e=new Board(base);e->hear(1000,{one,truck(1,-70,0x5F),other});assert(e->posted==Rows{"AXON|HIGH ALERT"});
        e->hear(3000,{truck(2),truck(2,-60,0x63)});assert(e->posted.size()==3 && e->notices("MOTIVE|HIGH ALERT")==1);delete e;
    }
    // Police gear waits behind neither maker's bar: at once with only theirs up, and as soon as without them behind another's.
    for(const bool behind:{false,true}) {
        uint32_t front[2]{};
        for(int with=0;with<2;++with) {
            auto* d=new Board(base);d->app->perform(K::BarNearby);
            for(uint32_t ms=1000;ms<40000 && !front[with];ms+=250) {
                if(ms==1000 && behind)d->hear(ms,{truck(1,-50,0x60)});else if(ms==2000 && with)d->hear(ms,{truck(1)});else if(ms==3000 && with)d->hear(ms,{truck(1,-50,0x63)});
                else if(ms==5000)d->hear(ms,{truck(1,-50,0x5F)});else d->tick(ms);
                if(!d->app->notices().empty() && !std::strcmp(d->app->notices().front().title,"AXON"))front[with]=ms;
            }
            assert(with==0 || (behind?d->notices("MOTIVE|HIGH ALERT")==1:d->app->notices().size()==1));delete d;
        }
        assert(front[0] && front[0]==front[1] && (behind || front[1]==5000));
    }
}

// Fourteen trucks in as many tables: one notice, one sound, one line; everything else as it was.
void convoy(uint32_t base) {
    auto* b=new Board(base);std::vector<S> road;
    for(unsigned n=1;n<=14;++n){road={truck(n,-90+int(n))};b->hear(n*2000,road);}
    assert(b->posted==Rows{"SAMSARA|HIGH ALERT"} && b->app->alertsTold()==1 && b->app->warnsTold()==0);
    assert(b->rows()==Rows{"SAMSARA x14"} && b->app->alerts().unseen()==1 && b->app->alertsNow()==1);
    assert(b->wifi.alerted()==14 && b->wifi.matched()==14);                 // The detector, and so the log and a drive's counts, has them all.
    const auto* any=b->row(truck(3).bssid);assert(any && !std::strcmp(any->why,"SAMSARA") && any->folded());
    // The large letters on Home, and the line under them, say it once.
    b->tick(29000);assert(!std::strcmp(b->app->overviewModel().state,"SAMSARA x14") && !std::strcmp(b->high(),"1") && !b->app->overviewModel().secondaryVisible);
    // Every other maker is told as before while the group is open, and once each.
    b->hear(30000,{truck(1,-50,0x5F)});b->hear(32000,{truck(1,-50,0x60)});b->hear(34000,{truck(1,-55,0x61,"MADE UP DASH 1")});
    b->hear(36000,{truck(2,-50,0x5F),truck(15)});
    assert(b->notices("AXON|HIGH ALERT")==2 && b->notices("NETRADYNE|HIGH ALERT")==1 && b->notices("DASH CAM|HIGH ALERT")==1 && b->posted.size()==5 && b->app->alertsTold()==5);
    assert(b->rows().size()==5 && !std::strcmp(b->high(),"5"));
    // ACK of the line, from its card. More join: still acknowledged. ALERTS' and Home's figures leave it out.
    b->app->perform(K::BarAlerts);std::size_t at=0;while(b->rows()[at].rfind("SAMSARA",0))++at;
    b->app->perform(lookout::SectionApp::RowBase+at);assert(!std::strcmp(b->app->alerts().cardModel().name,"SAMSARA"));
    b->app->perform(lookout::SectionApp::ButtonB);b->app->perform(K::BarHome);
    assert(b->app->alerts().unseen()==4);
    b->hear(38000,{truck(16,-40)});
    assert(b->app->alerts().unseen()==4 && b->rows().back()=="SAMSARA x16" && b->posted.size()==5 && !std::strcmp(b->high(),"4"));
    b->app->perform(K::HomeAck);b->hear(40000,{truck(17)});assert(!b->app->alerts().unseen() && b->app->notices().empty());
    // Long after: the next is told as the first was, new, with the others on a line of their own under it.
    b->tick(40000+hour);b->hear(41000+hour,{truck(18)});
    assert(b->notices("SAMSARA|HIGH ALERT")==2 && b->app->alerts().unseen()==1 && b->rows()[0]=="SAMSARA");
    {const auto r=b->rows();int before=0;for(const auto& one:r)before+=one=="SAMSARA x17";assert(before==1 && r.size()==6);}
    // OLD HIGH: each group is one there too, when none of it has been heard for a minute.
    b->app->perform(K::HomeAck);b->hear(43000+hour,{truck(19)});b->tick(43000+hour+2*minute);
    b->app->perform(K::OldHighHistory);{int now=0,then=0;for(const auto& one:b->rows()){now+=one=="SAMSARA x2";then+=one=="SAMSARA x17";}assert(now==1 && then==1 && b->app->alerts().listModel().count==b->rows().size());}
    delete b;
}
// Packs on a road, one truck every half minute, each heard for twenty seconds: an alert and a line for every ten
// minutes, and none between. The one that rides along is told as a stay, and is on no pack's line then.
void packs(uint32_t base) {
    auto* b=new Board(base);unsigned n=0;
    for(uint32_t s=0;s<40*60;s+=10){if(s%30==0)++n;b->hear(1000+s*1000,s%30<20?std::vector<S>{truck(n)}:std::vector<S>{truck(1,-50,0x77)});
        const unsigned want=1+s/600;assert(b->notices("SAMSARA|HIGH ALERT")==int(want) && b->posted.size()==want && b->rows().size()==want);}
    assert(b->rows()==(Rows{"SAMSARA x20","SAMSARA x20","SAMSARA x20","SAMSARA x20"}) && b->app->alerts().unseen()==4);
    // Each is acknowledged by itself.
    b->app->perform(K::BarAlerts);b->app->perform(lookout::SectionApp::RowBase+1);b->app->perform(lookout::SectionApp::ButtonB);b->app->perform(K::BarHome);
    assert(b->app->alerts().unseen()==3 && b->app->alerts().listed(3)->seen);
    b->app->perform(K::HomeAck);assert(!b->app->alerts().unseen());
    b->hear(2402000,{truck(500)});assert(b->app->alerts().unseen()==1 && b->rows()[0]=="SAMSARA" && b->notices("SAMSARA|HIGH ALERT")==5);
    delete b;
    auto* c=new Board(base);const S by=truck(1,-45);
    for(uint32_t s=0;s<=25*60;s+=10){std::vector<S> heard={by};if(s==300 || s==900 || s==960)heard.push_back(truck(2+s/60));c->hear(1000+s*1000,heard);}
    assert(c->posted==(Rows{"SAMSARA|HIGH ALERT","SAMSARA|NEAR AGAIN","SAMSARA|HIGH ALERT"}));
    {auto r=c->rows();std::sort(r.begin(),r.end());assert(r==(Rows{"SAMSARA","SAMSARA","SAMSARA x2"}));}
    delete c;
    // And beside a manager: what it tells comes in packs too, one alert for each on this board.
    auto* h=new Board(base);uint16_t number=0;
    for(uint32_t s=0;s<25*60;s+=60)assert(h->took(telling(truck(1+s/60),++number),1000+s*1000));
    assert(h->notices("SAMSARA|HIGH ALERT")==3 && h->posted.size()==3 && h->rows().size()==3);
    delete h;
}
// One heard all the while: told again at ten minutes, by itself, once; and Home, the card and ACK know it for one.
void stay(uint32_t base) {
    auto* b=new Board(base);const S by=truck(1,-45);
    for(uint32_t s=0;s<=20*60;s+=10) {
        std::vector<S> heard={by};if(s<=120)heard.push_back(truck(100+s/10,-80));
        b->hear(1000+s*1000,heard);
        if(s==590)assert(b->posted.size()==1);
        if(s==600)assert(b->posted.size()==2 && b->posted.back()=="SAMSARA|NEAR AGAIN" && b->app->alertsTold()==2);
    }
    assert(b->posted.size()==2);
    const auto* row=b->row(by.bssid);assert(row && row->persistence && row->stayMinutes==trucks::stayMinutes && !row->group && !row->seen);
    assert(b->rows()==(Rows{"SAMSARA","SAMSARA x13"}));
    // Its card says why, in the words a tracker's does.
    b->app->perform(K::BarAlerts);b->app->perform(lookout::SectionApp::RowBase);
    assert(!std::strcmp(b->app->alerts().cardModel().why,"HERE AGAIN AFTER 10 MIN"));
    b->app->perform(b->app->alerts().cardModel().footer[0].action);assert(field(b->app->alerts(),"REASON")=="10 MIN LATER");
    b->app->perform(K::BarHome);assert(std::strstr(b->app->overviewModel().detail,"HIGH PERSISTENCE"));
    // ACK holds while it stays, though it drops out of earshot for a minute and a half; the group's line is its own to acknowledge.
    b->app->perform(K::BarAlerts);b->app->perform(lookout::SectionApp::RowBase);b->app->perform(lookout::SectionApp::ButtonB);b->app->perform(K::BarHome);
    b->hear(1000+20*60000+90000,{by});assert(b->app->alerts().unseen()==1 && b->row(by.bssid)->seen && b->posted.size()==2);
    b->hear(1000+30*60000,{by});assert(b->posted.size()==2);                // Away and back in the one stay: no third notice.
    delete b;
    // An acknowledged group's truck that stays is new.
    auto* c=new Board(base);c->hear(1000,{by});c->app->perform(K::HomeAck);assert(!c->app->alerts().unseen());
    for(uint32_t s=10;s<=600;s+=10)c->hear(1000+s*1000,{by});
    assert(c->app->alerts().unseen()==1 && c->notices("SAMSARA|NEAR AGAIN")==1);
    delete c;
    // Two that come to it in one table, beside something just raised: each is told, once the bar is free.
    auto* d=new Board(base);const S also=truck(2,-50);
    for(uint32_t s=0;s<600;s+=10)d->hear(1000+s*1000,{by,also});
    d->hear(601000,{by,also,truck(1,-50,0x5F)});assert(d->posted.back()=="AXON|HIGH ALERT" && d->notices("SAMSARA|NEAR AGAIN")==0);
    for(uint32_t s=603;s<=640;s+=2)d->hear(s*1000,{by,also});
    assert(d->notices("SAMSARA|NEAR AGAIN")==2 && d->posted.size()==4 && d->app->alerts().unseen()==3);
    delete d;
}
// Trucks parked all round come to their ten minutes together. Each is told, but never over something else: police
// gear raised in the middle of it has the bar at once, and no notice is refused.
void lot(uint32_t base) {
    for(const uint32_t every:{2000u,6500u}) {
        auto* b=new Board(base);b->app->perform(K::BarNearby);std::vector<S> parked;for(unsigned n=1;n<=12;++n)parked.push_back(truck(n));
        uint32_t t=1000,axon=0;
        for(;t<1000000;t+=every) {
            auto heard=parked;if(t>=640000){heard.push_back(truck(1,-50,0x5F));}
            b->hear(t,heard);
            if(t>=640000 && !axon){axon=t;assert(!std::strcmp(b->app->notices().front().title,"AXON") && b->notices("AXON|HIGH ALERT")==1);}
            for(uint32_t u=t+500;u<t+every;u+=500)b->tick(u);
            assert(b->app->notices().size()<=1);
        }
        assert(axon && !b->app->notices().dropped() && b->notices("SAMSARA|NEAR AGAIN")==12 && b->notices("SAMSARA|HIGH ALERT")==1 && b->app->alertsTold()==14 && b->app->alerts().unseen()==13);
        delete b;
    }
    // Acknowledged while they wait: read, and not said after it.
    auto* c=new Board(base);for(uint32_t s=0;s<=606;s+=2)c->hear(1000+s*1000,{truck(1),truck(2),truck(3)});
    assert(c->notices("SAMSARA|NEAR AGAIN")==1 && c->app->alerts().unseen()==3);
    c->app->perform(K::HomeAck);assert(c->app->notices().empty());
    for(uint32_t s=608;s<=660;s+=2)c->hear(1000+s*1000,{truck(1),truck(2),truck(3)});
    assert(c->notices("SAMSARA|NEAR AGAIN")==1 && !c->app->alerts().unseen());
    delete c;
}
// One that stayed, left, and comes back when its hour is long over is a new truck, though its row never left the table.
void comesBack(uint32_t base) {
    auto* b=new Board(base);for(uint32_t s=0;s<=660;s+=10)b->hear(1000+s*1000,{truck(1)});
    b->app->perform(K::HomeAck);assert(b->posted.size()==2 && !b->app->alerts().unseen());
    b->tick(3*hour-5000);b->hear(3*hour,{truck(1)});
    assert(b->posted.size()==3 && b->posted.back()=="SAMSARA|HIGH ALERT" && b->app->alertsTold()==3 && b->app->alerts().unseen()==1 && b->rows()==Rows{"SAMSARA"});
    b->app->perform(K::HomeAck);
    // And into a pack others have begun, it is one more of that.
    b->tick(6*hour-5000);b->hear(6*hour,{truck(2)});assert(b->posted.back()=="SAMSARA|HIGH ALERT" && b->posted.size()==4);
    b->tick(6*hour+20000);b->hear(6*hour+30000,{truck(1)});
    assert(b->posted.size()==4 && b->rows()==Rows{"SAMSARA x2"});
    // Told by a manager, the same.
    auto* c=new Board(base);assert(c->took(telling(truck(1),1),1000) && c->took(telling(truck(1),2),11*minute));
    c->app->perform(K::HomeAck);c->tick(3*hour-5000);assert(c->took(telling(truck(1),3),3*hour) && c->posted.back()=="SAMSARA|HIGH ALERT" && c->posted.size()==3 && c->rows()==Rows{"SAMSARA"} && c->app->alerts().unseen()==1);
    delete b;delete c;
}
// Acknowledged, a stay stays so: out of earshot for some minutes and back it is not told again, and is not new.
void earshot(uint32_t base) {
    auto* b=new Board(base);for(uint32_t s=0;s<=600;s+=10)b->hear(1000+s*1000,{truck(1)});
    b->app->perform(K::HomeAck);b->hear(740000,{truck(1)});assert(!b->app->alerts().unseen() && !std::strcmp(b->high(),"0") && b->posted.size()==2);
    b->hear(1500000,{truck(1)});assert(!b->app->alerts().unseen() && b->posted.size()==2);
    delete b;
    // Its row dropped and begun anew, it is a truck of the group, and a stay again only after ten minutes more.
    auto* c=new Board(base);assert(!c->wifi.alerted());
    for(uint32_t s=0;s<=610;s+=10)c->hear(1000+s*1000,{truck(1)});
    c->app->perform(K::HomeAck);c->hear(5*minute+610000,{truck(1)});assert(!c->app->alerts().unseen());
    delete c;
}
// A tap makes the list just before the board comes to the table with the next group's first: it is new all the same.
void tapBetween() {
    auto* b=new Board;for(unsigned n=1;n<=5;++n)b->hear(n*2000,{truck(n)});
    b->app->perform(K::HomeAck);b->tick(2*hour);
    const S next=truck(50);assert(b->wifi.pass(&next,1,b->at(2*hour+1000)));
    b->app->perform(K::OldHighHistory);b->app->perform(K::BarHome);b->tick(2*hour+1010);
    assert(b->posted.back()=="SAMSARA|HIGH ALERT" && b->app->alerts().unseen()==1 && !std::strcmp(b->high(),"1") && b->rows()==(Rows{"SAMSARA","SAMSARA x5"}));
    delete b;
}
// What was pressed is what opens, though another stands for the group by the time the finger lifts.
void presses(skateboard::Size size) {
    using namespace skateboard;
    auto* b=new Board(0,false,size);b->hear(1000,{truck(1,-50)});b->hear(2000,{truck(1,-50),truck(2,-60)});b->tick(12000);
    const auto where=[&](Board* on,Action wanted){for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(on->app->hits(size).at({x,y})==wanted)return Point{x,y};assert(false);return Point{};};
    const auto change=[&](uint32_t ms){b->hear(ms,{truck(1,-80),truck(2,-40)});};
    b->app->perform(K::BarAlerts);assert(b->app->alerts().listModel().count==1);
    const uint32_t first=b->row(truck(1).bssid)->key,second=b->row(truck(2).bssid)->key;
    Point p=where(b,lookout::SectionApp::RowBase);
    assert(!b->app->dispatch({PointerPhase::Down,p,b->input.generation()},true));
    change(13000);assert(b->app->alerts().findMatch(first)->folded() && b->app->alerts().findMatch(second)->together==2);
    if(const Action did=b->app->dispatch({PointerPhase::Up,p,b->input.generation()},true))b->app->perform(did);
    assert(b->app->alerts().page()==A::Alert && b->app->alerts().focusKey()==first);
    b->app->perform(lookout::SectionApp::ButtonA);assert(b->app->alerts().page()==A::Hunt);      // FIND looks for that one,
    uint8_t to[6];uint8_t channel=0;assert(b->app->findWifiTarget(to,channel) && !std::memcmp(to,truck(1).bssid,6) && channel==6);
    change(15000);assert(b->app->findWifiTarget(to,channel) && !std::memcmp(to,truck(1).bssid,6));   // and goes on doing so.
    // Home's band the same.
    b->hear(17000,{truck(1,-40),truck(2,-60)});b->app->perform(K::BarHome);p=where(b,K::HomeMatch);
    b->app->dispatch({PointerPhase::Down,p,b->input.generation()},true);change(18000);
    if(const Action did=b->app->dispatch({PointerPhase::Up,p,b->input.generation()},true))b->app->perform(did);
    assert(b->app->child()==K::Alerts && b->app->alerts().focusKey()==first);
    delete b;
    // The notice opens the truck it was about, and Home does not say the group's notice over the group.
    auto* c=new Board(0,false,size);c->app->perform(K::BarNearby);c->hear(1000,{truck(1,-80)});c->hear(2000,{truck(1,-80),truck(2,-40)});
    const uint32_t told=c->row(truck(1).bssid)->key;assert(c->app->bannerShown());
    c->app->perform(K::BarHome);assert(!c->app->bannerShown());c->app->perform(K::BarNearby);
    c->app->perform(K::OpenNoticeMatch);assert(c->app->alerts().focusKey()==told && !std::strcmp(c->app->alerts().cardModel().signal,"-80 dBm"));
    // ACK from that card is the group's, and answers what is waiting of it.
    c->app->perform(lookout::SectionApp::ButtonB);assert(!c->app->alerts().unseen() && c->app->alerts().findMatch(told)->seen);
    c->app->perform(lookout::SectionApp::ButtonB);assert(c->app->alerts().unseen()==1);             // UNACK.
    delete c;
    // ACK ALL with the finger down while a truck joins: the line was read, and is acknowledged. Something else is not.
    auto* d=new Board(0,false,size);d->hear(1000,{truck(1,-50)});d->app->perform(K::BarHome);p=where(d,K::HomeAck);
    d->app->dispatch({PointerPhase::Down,p,d->input.generation()},true);d->hear(2000,{truck(2,-40)});
    if(const Action did=d->app->dispatch({PointerPhase::Up,p,d->input.generation()},true))d->app->perform(did);
    assert(!d->app->alerts().unseen());
    delete d;
}
void settings() {
    // TELL ME nothing: listed, not said, and not said later, the first and the stay alike.
    auto* b=new Board;auto v=b->app->settings().values();v.alertMinimum=2;b->app->loadSettings(v);
    b->hear(1000,{truck(1)});b->hear(3000,{truck(1),truck(2)});assert(b->posted.empty() && !b->app->alertsTold() && b->rows()==Rows{"SAMSARA x2"});
    v.alertMinimum=0;b->app->loadSettings(v);b->hear(5000,{truck(1),truck(3)});assert(b->posted.empty() && b->rows()==Rows{"SAMSARA x3"});
    v.alertMinimum=2;b->app->loadSettings(v);for(uint32_t s=10;s<=590;s+=10)b->hear(1000+s*1000,{truck(1),truck(2),truck(3)});
    b->hear(606000,{truck(1),truck(2),truck(3)});                              // All three have stayed; one to a table is listed so.
    v.alertMinimum=0;b->app->loadSettings(v);for(uint32_t s=610;s<=660;s+=10)b->hear(1000+s*1000,{truck(1),truck(2),truck(3)});
    assert(b->app->alerts().unseen()==3 && b->posted.empty() && !b->app->alertsTold());
    delete b;
    // The family's switch: not listed and not counted while off. On again, nothing is replayed, and the next truck is told.
    auto* c=new Board;v=c->app->settings().values();v.cameras=false;c->app->loadSettings(v);
    c->hear(1000,{truck(1)});assert(c->posted.empty() && c->rows().empty());
    v.cameras=true;c->app->loadSettings(v);c->hear(3000,{truck(1)});assert(c->posted.empty() && c->rows()==Rows{"SAMSARA"});
    c->hear(5000,{truck(1),truck(2)});c->hear(7000,{truck(1),truck(2)});assert(c->posted==Rows{"SAMSARA|HIGH ALERT"} && c->rows()==Rows{"SAMSARA x2"});
    delete c;
    // The holder's own: never told, never counted. Said to be so later, it leaves the group, and the next truck is a first.
    auto* d=new Board;assert(d->app->alerts().mine().add(truck(1).bssid));
    d->hear(1000,{truck(1)});assert(d->posted.empty() && !d->app->alerts().unseen());
    d->hear(3000,{truck(1),truck(2)});assert(d->posted==Rows{"SAMSARA|HIGH ALERT"} && d->rows()==(Rows{"SAMSARA","SAMSARA"}) && d->app->alerts().unseen()==1);
    assert(d->app->alerts().mine().add(truck(2).bssid));d->hear(5000,{truck(1),truck(2)});assert(!d->app->alerts().unseen());
    d->hear(7000,{truck(3)});assert(d->notices("SAMSARA|HIGH ALERT")==2 && d->app->alerts().unseen()==1);
    delete d;
    // A first beside something worse to tell in one table is not lost: the next truck is told.
    auto* e=new Board;e->hear(1000,{truck(1),truck(1,-50,0x5F)});assert(e->posted==Rows{"AXON|HIGH ALERT"});
    e->hear(3000,{truck(2)});e->hear(5000,{truck(3)});assert(e->posted==(Rows{"AXON|HIGH ALERT","SAMSARA|HIGH ALERT"}) && e->rows().size()==2);
    delete e;
}
void relayed(uint32_t base) {
    // A handheld beside a manager: the first by the manager's word is told, the next joins without a notice, by either hearing.
    auto* b=new Board(base);assert(b->took(telling(truck(1),1),1000) && b->posted==Rows{"SAMSARA|HIGH ALERT"});
    assert(b->took(telling(truck(2),2),2000) && b->took(telling(truck(3),3),3000) && b->posted.size()==1 && b->app->alertsTold()==1 && b->rows()==Rows{"SAMSARA x3"});
    b->hear(4000,{truck(3),truck(4)});assert(b->posted.size()==1 && b->rows()==Rows{"SAMSARA x4"});     // One the manager told is not one more by its own radio.
    assert(!b->took(telling(truck(4),4),5000) && b->rows()==Rows{"SAMSARA x4"});                          // Nor the other way.
    nl::Alert axon=telling(truck(1,-50,0x5F),5);axon.entry=2;assert(b->took(axon,6000) && b->posted.back()=="AXON|HIGH ALERT");
    b->app->perform(K::HomeAck);assert(b->app->notices().empty());             // The first's notice too, though another stands for the line.
    // The manager says an address again when it has stayed: told here too, new, in the words of a stay, once.
    assert(b->took(telling(truck(1),6),1000+10*minute) && b->posted.back()=="SAMSARA|NEAR AGAIN" && b->app->alerts().unseen()==1);
    const auto* row=b->app->alerts().findMatch(told::keySpace|6);assert(row && row->persistence && row->relayed && !row->group);
    b->app->perform(K::OpenNoticeMatch);assert(b->app->alerts().focusKey()==(told::keySpace|6));b->app->perform(K::BarHome);
    const auto posted=b->posted.size();b->took(telling(truck(1),7),1000+13*minute);assert(b->posted.size()==posted);
    delete b;
    // Its own hearing opens it and the manager's joins it.
    auto* c=new Board(base);c->hear(1000,{truck(1)});assert(c->took(telling(truck(2),1),2000) && c->posted.size()==1 && c->rows()==Rows{"SAMSARA x2"});
    delete c;
    // Two boards: the manager says on every truck, as before, and the stay; the handheld tells what the manager tells.
    auto* m=new Board(base,true);auto* h=new Board(base);uint16_t number=0;
    for(uint32_t s=0;s<=660;s+=10) {
        std::vector<S> heard={truck(1)};if(s && s<=30)heard.push_back(truck(1+s/10));
        m->hear(1000+s*1000,heard);
        for(auto a:m->saidOn){a.number=++number;assert(h->took(a,1500+s*1000));}
        m->saidOn.clear();
    }
    const Rows both{"SAMSARA|HIGH ALERT","SAMSARA|NEAR AGAIN"};
    assert(number==5 && m->posted==both && h->posted==both && m->rows()==(Rows{"SAMSARA","SAMSARA x3"}));
    {auto r=h->rows();assert(r.size()==2 && ((r[0]=="SAMSARA" && r[1]=="SAMSARA x3") || (r[1]=="SAMSARA" && r[0]=="SAMSARA x3")));}
    delete m;delete h;
}
// Both boards hear the truck and the manager comes to its ten minutes first. One truck is one line on the handheld,
// its own; the notice opens it, ACK answers it, and the card has no second line for it.
void bothHear(uint32_t base,uint32_t later) {
    auto* h=new Board(base);h->app->perform(K::BarNearby);h->took(telling(truck(1),1),1000);
    for(uint32_t s=later;s<598;s+=6)h->hear(1500+s*1000,{truck(1)});
    assert(h->posted.size()==1 && !h->took(telling(truck(1),2),601000));
    assert(h->posted.size()==2 && h->posted.back()=="SAMSARA|NEAR AGAIN" && h->app->alertsTold()==2 && h->app->alerts().unseen()==1 && h->rows()==Rows{"SAMSARA"});
    h->hear(603000,{truck(1)});assert(h->rows()==Rows{"SAMSARA"} && h->app->bannerShown());
    auto* a=new Board(base);a->took(telling(truck(1),1),1000);for(uint32_t s=later;s<598;s+=6)a->hear(1500+s*1000,{truck(1)});
    a->took(telling(truck(1),2),601000);a->hear(603000,{truck(1)});a->app->perform(K::HomeAck);
    assert(a->app->notices().empty() && !a->app->alerts().unseen());delete a;
    h->app->perform(K::OpenNoticeMatch);
    assert(h->app->child()==K::Alerts && h->app->alerts().page()==A::Alert && h->app->alerts().focusKey()==h->row(truck(1).bssid)->key);
    for(uint32_t s=605;s<900;s+=6)h->hear(s*1000,{truck(1)});
    assert(h->posted.size()==2);                                              // Its own ten minutes are the same stay.
    delete h;
    // Heard here only after the manager told: the notice, still up, opens this board's row of it.
    auto* c=new Board(base);c->app->perform(K::BarNearby);c->took(telling(truck(1),1),1000);assert(c->took(telling(truck(1),2),601000));
    c->hear(604000,{truck(1)});assert(c->app->bannerShown());c->app->perform(K::OpenNoticeMatch);
    assert(c->app->child()==K::Alerts && c->app->alerts().focusKey()==c->row(truck(1).bssid)->key);
    delete c;
}
// A truck the manager hears again after ten minutes away is raised and has stayed in one table: said on once.
void saidOnce(uint32_t base) {
    auto* m=new Board(base,true);m->hear(1000,{truck(1)});assert(m->saidOn.size()==1);m->tick(20000);
    m->hear(12*minute,{truck(1)});assert(m->saidOn.size()==2 && m->posted.back()=="SAMSARA|NEAR AGAIN");
    m->hear(4*hour,{truck(1)});assert(m->saidOn.size()==3);
    delete m;
    // Many that stay together are said on one to a table, and each once: the manager has few places for them.
    auto* n=new Board(base,true);std::vector<S> parked;for(unsigned i=1;i<=12;++i)parked.push_back(truck(i));
    auto v=n->app->settings().values();v.alertMinimum=2;n->app->loadSettings(v);
    n->hear(1000,parked);n->saidOn.clear();
    for(uint32_t s=2;s<=700;s+=2){const auto before=n->saidOn.size();n->hear(1000+s*1000,parked);assert(n->saidOn.size()<=before+1);}
    assert(n->saidOn.size()==12 && n->posted.empty());
    delete n;
}
// The handheld's row makes way in a full table and is begun anew. The manager raises the truck again soon after:
// no second stay, since its ten minutes began anew too.
void rowRenewed(uint32_t base) {
    auto* h=new Board(base);h->hear(1000,{truck(1)});h->took(telling(truck(1),1),1500);
    for(uint32_t s=10;s<=610;s+=10)h->hear(1000+s*1000,{truck(1)});
    h->took(telling(truck(1),2),613000);assert(h->notices("SAMSARA|NEAR AGAIN")==1);
    unsigned id=0;for(unsigned k=0;k<4;++k){std::vector<S> crowd;for(int i=0;i<512;++i)crowd.push_back(truck(id++,-50,0x77));h->hear(690000+k*1000,crowd);}
    assert(!h->row(truck(1).bssid));
    h->hear(760000,{truck(1)});h->took(telling(truck(1),3),762000);h->tick(780000);assert(h->notices("SAMSARA|NEAR AGAIN")==1);
    delete h;
}
// Trucks never cost police gear its alert, its place in front or its row.
void police(uint32_t base) {
    const S axon=truck(1,-70,0x5F),by=truck(1,-40);
    for(int order=0;order<2;++order) {                            // Both raised by one pass, in either order.
        auto* b=new Board(base);b->hear(1000,order?std::vector<S>{axon,by}:std::vector<S>{by,axon});
        assert(b->posted==Rows{"AXON|HIGH ALERT"} && b->rows().size()==2 && b->app->alerts().unseen()==2);
        b->hear(3000,{truck(2)});assert(b->posted.size()==1 || b->posted.back()=="SAMSARA|HIGH ALERT");
        delete b;
    }
    // Two seconds after a pack's first, its bar gives way. A medium alert's does not take a HIGH's.
    auto* b=new Board(base);b->app->perform(K::BarNearby);b->hear(1000,{by});assert(!std::strcmp(b->app->notices().front().title,"SAMSARA"));
    b->hear(3000,{by,axon});assert(!std::strcmp(b->app->notices().front().title,"AXON") && b->app->notices().size()==1 && b->app->alertsTold()==2);
    delete b;
    // Hundreds of trucks after it, and a road so busy the table lets everything go: its row is still there, not acknowledged.
    auto* c=new Board(base);c->hear(1000,{axon});uint32_t t=3000;
    for(unsigned n=1;n<=300;++n,t+=2000)c->hear(t,{truck(n)});
    unsigned id=0;for(unsigned k=0;k<6;++k,t+=70000){std::vector<S> crowd;for(int i=0;i<512;++i)crowd.push_back(truck(id++,-50,0x77));c->hear(t,crowd);}
    const auto rows=c->rows();assert(std::count(rows.begin(),rows.end(),"AXON")==1 && c->notices("AXON|HIGH ALERT")==1);
    delete c;
}
// Behind another bar, a pack's first waits; police gear raised after it does not wait for it too.
void queue(uint32_t base) {
    uint32_t front[2]{};
    for(int with=0;with<2;++with) {
        auto* b=new Board(base);b->app->perform(K::BarNearby);
        for(uint32_t ms=1000;ms<40000 && !front[with];ms+=250) {
            if(ms==1000)b->hear(ms,{truck(1,-50,0x60)});else if(ms==3000 && with)b->hear(ms,{truck(1)});else if(ms==5000)b->hear(ms,{truck(1,-50,0x5F)});else b->tick(ms);
            if(!b->app->notices().empty() && !std::strcmp(b->app->notices().front().title,"AXON"))front[with]=ms;
        }
        delete b;
    }
    assert(front[0] && front[0]==front[1]);
    // Nor when a MED came between them.
    for(int with=0;with<2;++with) {
        front[with]=0;auto* b=new Board(base);b->app->perform(K::BarNearby);
        for(uint32_t ms=1000;ms<60000 && !front[with];ms+=250) {
            if(ms==1000)b->hear(ms,{truck(1,-50,0x60)});else if(ms==3000 && with)b->hear(ms,{truck(1)});else if(ms==4000)b->hear(ms,{truck(1,-50,0x62)});
            else if(ms==5000)b->hear(ms,{truck(1,-50,0x5F)});else b->tick(ms);
            if(!b->app->notices().empty() && !std::strcmp(b->app->notices().front().title,"AXON"))front[with]=ms;
        }
        delete b;
    }
    assert(front[0] && front[0]==front[1]);
    // One passed over, and everything acknowledged: when it has stayed, its bar shows.
    auto* g=new Board(base);uint32_t s=1000;
    for(;s<8000;s+=250){if(s==1000)g->hear(s,{truck(1,-50,0x60)});else if(s==3000)g->hear(s,{truck(1)});else if(s==5000)g->hear(s,{truck(1,-50,0x5F)});else g->tick(s);}
    g->app->perform(K::HomeAck);bool shown=false;
    for(;s<800000 && !shown;s+=1000){if(s/1000%5==0)g->hear(s,{truck(1)});else g->tick(s);shown=!g->app->notices().empty() && !std::strcmp(g->app->notices().front().message,"NEAR AGAIN");}
    assert(shown);delete g;
    // A stay acknowledged stays so when, over an hour after, a new pack begins while its row is still listed.
    auto* h=new Board(base);for(s=1000;s<700000;s+=5000)h->hear(s,{truck(1)});h->app->perform(K::HomeAck);assert(!h->app->alerts().unseen());
    for(;s<700000+70*minute;s+=60000)h->tick(s);
    h->hear(s,{truck(2)});assert(h->app->alerts().unseen()==1);delete h;
    // Listed beside police gear and acknowledged with it: when the pack is told at last, its line is new.
    auto* c=new Board(base);c->hear(1000,{truck(1),truck(1,-50,0x5F)});c->app->perform(K::HomeAck);assert(!c->app->alerts().unseen());
    c->hear(60000,{truck(2)});assert(c->notices("SAMSARA|HIGH ALERT")==1 && c->app->alerts().unseen()==1);
    delete c;
    // Trucks that all stayed do not cost it its row either, nor does one truck among a hundred other cameras.
    auto* d=new Board(base);d->hear(1000,{truck(1,-70,0x5F)});std::vector<S> parked;for(unsigned n=1;n<=130;++n)parked.push_back(truck(n));
    uint32_t t=3000;for(;t<1000000;t+=5000)d->hear(t,parked);
    unsigned id=0;for(unsigned k=0;k<6;++k,t+=70000){std::vector<S> crowd;for(int i=0;i<512;++i)crowd.push_back(truck(id++,-50,0x77));d->hear(t,crowd);}
    {const auto r=d->rows();assert(std::count(r.begin(),r.end(),"AXON")==1);}
    delete d;
    auto* e=new Board(base);e->hear(1000,{truck(1,-70,0x5F)});for(unsigned n=0;n<127;++n)e->hear(3000+n*1000,{truck(n,-60,0x60)});
    e->hear(140000,{truck(1)});t=210000;for(unsigned k=0;k<6;++k,t+=70000){std::vector<S> crowd;for(int i=0;i<512;++i)crowd.push_back(truck(id++,-50,0x77));e->hear(t,crowd);}
    {const auto r=e->rows();assert(std::count(r.begin(),r.end(),"AXON")==1);}
    delete e;
    // A board at a desk for a day, long after a dozen trucks went by: nothing is told of them.
    auto* f=new Board(base);std::vector<S> gone;for(unsigned n=1;n<=12;++n)gone.push_back(truck(n));f->hear(1000,gone);f->app->perform(K::HomeAck);
    for(uint32_t m=1;m<=26*60;m+=2)f->hear(1000+m*minute,{truck(1,-50,0x77)});
    assert(f->posted.size()==1 && !f->app->alerts().unseen());
    delete f;
}
// A truck that rides along, heard only now and then on a road whose table lets its row go each time: told as a stay, once.
void ridesAlong(uint32_t base) {
    for(const uint32_t every:{70u,130u}) {
        auto* b=new Board(base);unsigned id=0;
        for(uint32_t s=0;s<=60*60;s+=10) {
            std::vector<S> heard;if(s%every==0)heard.push_back(truck(1));
            for(int i=0;i<150;++i)heard.push_back(truck(id++%60000,-50,0x77));
            b->hear(1000+s*1000,heard);
        }
        assert(b->notices("SAMSARA|HIGH ALERT")==1 && b->notices("SAMSARA|NEAR AGAIN")==1);
        delete b;
    }
}
// A card left open on the oldest pack while a seventh begins: ACK is not the new one's, which nobody has read.
void ackLate(uint32_t base) {
    auto* b=new Board(base);for(unsigned n=0;n<6;++n)b->hear(1000+n*11*minute,{truck(1+n)});
    b->app->perform(K::BarAlerts);assert(b->rows().size()==6);std::size_t at=0;while(b->app->alerts().listed(at)->pack!=1)++at;
    b->app->perform(lookout::SectionApp::RowBase+at);assert(b->app->alerts().page()==A::Alert);
    b->tick(1000+66*minute);assert(b->app->managerTold(telling(truck(50),1),b->app->listSum(),b->at(1000+66*minute)));
    b->app->perform(lookout::SectionApp::ButtonB);b->tick(1100+66*minute);
    assert(b->app->alerts().unseen()==7 && !b->app->alerts().trucks().seen(b->app->alerts().trucks().now()));
    delete b;
}
// RADAR marks every truck it hears as the alert it is, not only the one that stands for the rest.
void scope() {
    auto* b=new Board;auto* room=new lookout::Radar;b->app->radarRoom(room);
    b->hear(1000,{truck(1,-50),truck(2,-60),truck(3,-70)});b->app->perform(K::OpenMenu);b->app->perform(K::MenuBase+5);assert(b->app->radarOpen());
    for(unsigned n=1;n<=3;++n)b->app->radarHeard(truck(n).bssid,false,int8_t(-50-int(n)*5),b->at(1500));
    b->tick(1600);b->tick(3000);
    const auto& v=b->app->radarView();unsigned marked=0;for(std::size_t i=0;i<v.count;++i)marked+=v.dots[i].alert && !std::strcmp(v.dots[i].label,"SAMSARA");
    assert(marked==3);delete b;delete room;
}
}
int main() {
    assert(trucks::grouped("SAMSARA") && !trucks::grouped("AXON") && !trucks::grouped("SAMSARA 2") && !trucks::grouped("") && !trucks::grouped(nullptr));
    static_assert(trucks::stayMinutes==LOOKOUT_TRACKER_MINUTES && trucks::makers==2);
    assert(trucks::grouped("MOTIVE") && trucks::maker("SAMSARA")==0 && trucks::maker("MOTIVE")==1);
    for(const uint32_t base:{0u,0xFFFFF000u,0x7FFFF000u,uint32_t(0u-40*minute)}){alone(base);convoy(base);packs(base);police(base);queue(base);ridesAlong(base);ackLate(base);stay(base);lot(base);comesBack(base);earshot(base);relayed(base);saidOnce(base);rowRenewed(base);for(const uint32_t later:{0u,20u,60u})bothHear(base,later);}   // The clock going round, and past its middle.
    for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}})presses(size);
    for(const uint32_t base:{0u,0xFFFFF000u,0x7FFFF000u,uint32_t(0u-40*minute)}){apart(base);twoMakers(base);}
    settings();scope();tapBetween();
    std::printf("truck group: fourteen trucks one notice and one line, a stay told again by itself, every other maker as before, ACK held, a new alert and line after ten minutes, the manager's told once, TELL ME, the clock going round; police gear never behind a truck\n");
}
