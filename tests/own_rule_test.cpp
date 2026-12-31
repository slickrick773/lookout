// The rule for the holder's own list (LookoutApp::noticeWatched), held against many made-up mixes, each run twice: with no list
// and with one. With a list, no alert of Lookout's own may have its bar later, for a shorter time, lower or not at all; a thing
// sounds and lights the screen once each time it is told; a mapped reader's bar never lies over anything heard; and one of his
// is up as soon as nothing else is. And in every room that can run out nothing of Lookout's own is lost for his: a row of ALERTS, a
// mark of a saved drive, what is said on to another board. What is heard, when, and what is on the list is drawn from a seed. In one
// mix of six a street of things on his list goes by. Made-up names, places and addresses.
#include "device_tracker.h"
#include "drive_route.h"
#include "lookout_app.h"
#include "manager_sound.h"
#include "network_tracker.h"
#include "own_watch.h"
#include "told_alerts.h"
#include "skateboard/core/client_link.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
using namespace lookout::ownwatch;
namespace recon=lookout::recon;namespace nl=skateboard::core::nodelink;namespace told=lookout::told;
using App=lookout::LookoutApp;using lookout::manager::SoundPick;using skateboard::core::OwnHeard;
namespace {
// What the test asks of the pages: the notice that has the bar, one of his that is not in their line too, and how many
// times they have asked for the screen's light.
skateboard::Notice inFront(const App& app) {return app.inFront();}
uint32_t lights(const App& app) {return app.noticesTold();}

struct Dice {
    uint32_t x;
    uint32_t next() {x^=x<<13;x^=x>>17;x^=x<<5;return x;}
    uint32_t under(uint32_t n) {return next()%n;}
    bool one(uint32_t in) {return !under(in);}
};
const recon::WatchEntry makers[]={{{0x02,0x00,0x5E},"MADE UP CAM"},{{0x02,0x00,0x5D},"SAMSARA"},{{0x02,0x00,0x5C},"MOTIVE"}};
const recon::BleWatchEntry signs[]={{recon::noCompany,"BENCH GEAR","MADE UP GEAR",recon::watchWarn},{0x0ABC,"","MADE UP TAG",recon::watchCorroborate,0,0xFFFF,10}};
const recon::NameWatchEntry names[]={{"BENCH MED","MADE UP MED",recon::watchWarn},{"","MADE UP DRONE",recon::watchAlert,recon::networkRemoteId}};
const uint8_t families[]={lookout::family::Cameras,lookout::family::Vehicles,lookout::family::Vehicles,lookout::family::Other,lookout::family::Other,lookout::family::Other,lookout::family::Other};

enum Kind : uint8_t {PlainNet,CamNet,MedNet,TruckNet,DroneNet,PlainBle,CamBle,MedBle,Tag,PlainClient,CamClient,MedClient,kinds};
struct Thing {
    Kind kind;uint8_t address[6];std::string name;uint16_t company=recon::noCompany;
    uint32_t from=0,to=0,back=0,backTo=0,evidentAt=0;      // Heard from, to; and again. When it first shows the name or flag it is known by.
    uint32_t asksAt=0,joinsAt=0;bool asks=false,joins=false;      // A Wi-Fi device's two ways of being heard.
    uint32_t elseAt=0;                                     // From then on it shows another name, that nobody watches for.
    uint32_t muteAt=0,muteTo=0;                            // Between these it asks for nothing, joined or not.
    bool evident(uint32_t ms) const {return ms>=evidentAt;}
    bool asking(uint32_t ms) const {return asks && ms>=asksAt && !(muteAt && ms>=muteAt && ms<muteTo);}
    const char* shows(uint32_t ms) const {return !evident(ms)?"":elseAt && ms>=elseAt?"HOME":name.c_str();}
    bool here(uint32_t ms) const {return (ms>=from && ms<to) || (back && ms>=back && ms<backTo);}
    int radio() const {return kind<PlainBle?0:kind<PlainClient?1:2;}
    // Which entry of Lookout's own list it is, and how high: 0, none.
    uint16_t entry() const {return kind==CamNet || kind==CamBle || kind==CamClient?1:kind==TruckNet?(address[2]==0x5D?2:3):kind==MedBle?4:kind==MedNet || kind==MedClient?6:kind==DroneNet?7:0;}
};
struct Said {uint32_t ms;int what;nl::Alert plain,his;bool own;};   // From another board: of a thing, without a list there and with the same one.
struct Plain {uint32_t ms;bool mapped;};
struct Mix {
    std::vector<Thing> things;std::vector<Said> said;std::vector<Plain> plain;std::string list,second;
    uint32_t end=0,step=250,listAt=0,secondAt=0;uint8_t tellMe=0;bool vehicles=true,otherHasList=false;int mine=-1;
    uint32_t alongAt=0;bool away=false;                                                    // When a tag has come along by more than the clock. `away`: with NEARBY open, not Home.
};
Mix mixOf(uint32_t seed) {
    Dice dice{seed*2654435761u+1};for(int i=0;i<4;++i)dice.next();
    Mix m;const bool lasting=dice.one(12);                 // Long enough for a tag or a truck to have stayed.
    m.end=lasting?800000:60000+dice.under(3)*100000;m.step=lasting?500:250;
    m.tellMe=dice.one(6)?2:static_cast<uint8_t>(dice.under(2)*dice.under(2));m.vehicles=!dice.one(5);
    const unsigned count=2+dice.under(14);
    for(unsigned i=0;i<count;++i) {
        Thing t{};t.kind=static_cast<Kind>(dice.under(kinds));if(t.kind==Tag && !lasting)t.kind=CamBle;
        const uint8_t third=t.kind==CamNet || t.kind==CamBle || t.kind==CamClient?0x5E:t.kind==TruckNet?(dice.one(3)?0x5C:0x5D):t.kind==DroneNet?0x72:0x70;
        const uint8_t a[6]={0x02,0x00,third,0,0,static_cast<uint8_t>(i+1)};std::memcpy(t.address,a,6);
        t.name=t.kind==PlainNet?(dice.one(2)?"CPD-UNIT":"HOME"):t.kind==MedNet || t.kind==MedClient?"BENCH MED":t.kind==MedBle?"BENCH GEAR":t.kind==PlainBle?"Joe's pen":t.kind==PlainClient?"CPD-UNIT":"";
        if(t.kind==Tag)t.company=0x0ABC;
        t.from=1000+dice.under(lasting?200000:m.end-20000);t.to=dice.one(2) || lasting?m.end:t.from+1000+dice.under(60000);
        if(t.to<m.end && dice.one(2)){t.back=t.to+(dice.one(2)?135000:5000+dice.under(60000));t.backTo=t.back+5000+dice.under(60000);}
        t.evidentAt=dice.one(4) && (t.kind==MedNet || t.kind==DroneNet || t.kind==MedClient)?t.from+dice.under(20000):0;
        if(t.radio()==2){const auto how=dice.under(4);t.asks=t.kind==MedClient || how!=1;t.joins=how!=0;t.asksAt=how==2?t.from+dice.under(20000):0;t.joinsAt=how==3?t.from+dice.under(20000):0;}
        m.things.push_back(t);
    }
    if(dice.one(4))m.mine=static_cast<int>(dice.under(count));
    // Drawn apart, so that what is above stays the mix of its seed. A name given up for another, a tag that shows its sign late or
    // comes along, and a street of things on his list, with some of Lookout's own among them.
    Dice more{seed*40503u+7};for(int i=0;i<4;++i)more.next();
    m.away=more.one(2);if(lasting && more.one(2))m.alongAt=100000+more.under(300000);
    for(auto& t:m.things) {
        if((t.kind==MedNet || t.kind==MedClient) && more.one(3))t.elseAt=t.from+20000+more.under(60000);
        if(t.asks && t.joins && more.one(3)){t.muteAt=t.asksAt+10000+more.under(30000);t.muteTo=t.muteAt+125000+more.under(30000);}
        if(t.kind==Tag && more.one(3))t.evidentAt=t.from+more.under(150000);
    }
    const bool street=!lasting && more.one(6);
    if(street) {
        const unsigned many=20+more.under(more.one(3)?300:150);const unsigned ours=more.one(3)?3:12;
        for(unsigned i=0;i<many;++i) {
            Thing t{};t.kind=more.one(ours)?(more.one(2)?CamNet:MedNet):more.one(8)?PlainClient:PlainNet;
            const uint8_t a[6]={0x02,0x00,static_cast<uint8_t>(t.kind==CamNet?0x5E:0x70),0,static_cast<uint8_t>(1+i/200),static_cast<uint8_t>(i%200)};std::memcpy(t.address,a,6);
            t.name=t.kind==MedNet?"BENCH MED":t.kind==CamNet?"":"CPD-UNIT";t.asks=t.kind==PlainClient;
            t.from=1000+more.under(m.end-10000);t.to=t.from+3000+more.under(more.one(4)?m.end:20000);
            m.things.push_back(t);
        }
    }
    // His list: kinds of thing, or one thing alone. Mostly there from the start; else read late, or changed for another.
    const auto lines=[&] {
        std::string all;const char* const each[]={"wifi=CPD-*","address=02:00:5E","address=02:00:5D","wifi=BENCH MED","ble=Joe*","ble=BENCH GEAR","address=02:00:72"};
        for(const char* one:each)if(dice.one(3))all+=std::string(one)+"\n";
        for(const auto& t:m.things)if(dice.one(4)){char line[32];std::snprintf(line,sizeof line,"address=02:00:%02X:00:00:%02X\n",t.address[2],t.address[5]);all+=line;}
        if(street && all.find("CPD")==std::string::npos)all+="wifi=CPD-*\n";
        return all.empty()?std::string("address=02:00:5E\n"):all;
    };
    m.list=lines();if(!lasting && dice.one(5))m.listAt=1000+dice.under(m.end/2);
    if(!lasting && !m.listAt && dice.one(5)){m.second=lines();m.secondAt=1000+dice.under(m.end/2);}
    // Not both: a row forgets what it was marked by when his list no longer has it, and by another name it is not found again.
    if(m.secondAt)for(auto& t:m.things)t.elseAt=0;
    m.otherHasList=!m.listAt && !m.secondAt && dice.one(2);
    OwnWatch own;OwnWatch::List* const to=own.spare();Parser parser(*to);parser.take(m.list.data(),m.list.size());parser.end();own.use();
    // Another board's alerts, of things heard here too or not; plain notices; a mapped reader now and then.
    for(unsigned n=dice.under(4);n--;) {
        const int what=static_cast<int>(dice.under(count));const Thing& t=m.things[what];if(t.kind==Tag)continue;
        Said s{};s.ms=2000+dice.under(m.end-10000);s.what=what;auto& a=s.plain;const uint16_t entry=t.entry();
        a.number=static_cast<uint16_t>(100+n);a.radio=static_cast<uint8_t>(t.radio()==0?nl::AlertWifi:t.radio()==1?nl::AlertBluetooth:nl::AlertWifiClient);a.entry=entry;a.channel=6;a.signal=-60;
        a.level=entry==4 || entry==6?nl::AlertWarn:nl::AlertHigh;std::memcpy(a.address,t.address,6);std::snprintf(a.name,sizeof a.name,"%s",t.name.c_str());
        s.his=a;
        if(m.otherHasList && (own.address(t.address) || own.name(t.radio()==1?OwnEntry::Ble:OwnEntry::Wifi,t.name.c_str()))) {
            s.own=true;s.his.level=nl::AlertHigh;
            if(entry)s.his.marks|=told::OnHisList|(a.level==nl::AlertWarn?told::MedOnLookouts:0);else s.his.entry=OwnWatch::onLink;
        }
        m.said.push_back(s);
    }
    // And a street that the other board alone has on its list, told between two tellings of its own.
    if(m.otherHasList && more.one(3))for(unsigned n=0;n<14;++n) {
        Thing t{};t.kind=PlainNet;const uint8_t a[6]={0x02,0x00,0x73,0,0,static_cast<uint8_t>(n)};std::memcpy(t.address,a,6);t.name="THEIRS";t.from=t.to=m.end;m.things.push_back(t);
        Said s{};s.ms=2000+more.under(m.end-10000);s.what=static_cast<int>(m.things.size())-1;s.own=true;auto& his=s.his;
        his.number=static_cast<uint16_t>(200+n);his.radio=nl::AlertWifi;his.entry=OwnWatch::onLink;his.level=told::HisLevel;his.channel=6;his.signal=-60;std::memcpy(his.address,a,6);std::snprintf(his.name,sizeof his.name,"THEIRS");
        s.plain=his;s.plain.entry=0;m.said.push_back(s);
    }
    if(!dice.one(3))for(unsigned n=dice.under(10);n--;)m.plain.push_back({1000+dice.under(dice.one(2)?15000:m.end-5000),false});
    if(!lasting && dice.one(3))for(unsigned n=1+dice.under(4);n--;)m.plain.push_back({1000+dice.under(m.end-5000),true});
    return m;
}

struct Tick {std::string who,says;skateboard::Role role;bool alert,mapped,lineFree,unseen,light,drawn;SoundPick::Tone tone;std::string under;};   // `under`: whose place in the line one of his lies over.
struct Posted {uint32_t ms;std::string who;uint8_t level;bool stay;};
struct Arrived {uint32_t ms;std::string who;uint16_t entry;uint8_t level;bool operator==(const Arrived& o) const {return ms==o.ms && who==o.who && entry==o.entry && level==o.level;}};
struct Run {
    std::vector<Tick> ticks;std::vector<Posted> posted;
    std::vector<std::map<std::string,int>> rows;               // ALERTS every ten seconds: whose, and how high.
    std::set<std::string> marks;bool more=false;std::size_t told=0;      // A saved drive's marks; and how many it met that were to be marked.
    std::vector<Arrived> arrived;                              // At the other board, of what this one says on.
};
bool cameAlong=false;                                          // What a board knows of a tag by the places it was heard in.
std::string nameOf(int radio,const uint8_t* a) {char text[24];std::snprintf(text,sizeof text,"%d %02X%02X%02X%02X",radio,a[2],a[3],a[4],a[5]);return text;}

Run run(const Mix& m,bool listed) {
    auto own=std::make_unique<OwnWatch>();recon::Watchlist list{makers,3,signs,2,names,2};list.own=own.get();
    lookout::NetworkTracker networks;lookout::DeviceTracker devices;lookout::ProbeTracker probes;skateboard::core::ClientTracker clients;lookout::airalert::Findings air;
    networks.watch(&list);devices.watch(&list);probes.watch(&list);networks.alertAgainAfter(2);devices.alertAgainAfter(2);probes.alertAgainAfter(2);
    lookout::LookoutFeeds feeds{};feeds.watchlist=&list;feeds.networks=&networks.store();feeds.networkPins=&networks.pins();feeds.devices=&devices.store();feeds.devicePins=&devices.pins();
    feeds.probes=&probes.store();feeds.clients=&clients.store();feeds.families=families;feeds.familyCount=7;feeds.air=&air;
    devices.onStaying([](void*,const recon::DeviceRow&){return cameAlong;},nullptr);feeds.cameAlong=[](void*,const recon::DeviceRow&){return cameAlong;};cameAlong=false;
    skateboard::Input input;auto app=std::make_unique<App>(input,skateboard::Size{480,320},feeds);assert(app->valid());
    App::Power power{};power.battery=100;power.external=true;app->power(power,100);
    auto set=app->settings().values();set.alertMinimum=m.tellMe;set.vehicles=m.vehicles;app->loadSettings(set);
    if(m.away)app->perform(App::BarNearby);
    // Another board beside this one, that is away from it for half of every pass of its own.
    struct Link {told::Teller teller{500};told::Heard hand;uint32_t now=0;} link;
    app->onTold([](void* to,const nl::Alert& a){auto& l=*static_cast<Link*>(to);l.teller.tell(a,l.now);},&link);
    auto route=std::make_unique<lookout::drives::Route>();route->clear();std::set<std::string> met;
    const auto passed=[&](const Thing& t,uint32_t ms) {
        const lookout::drives::Heard h{t.address,t.radio()==1,t.shows(ms),t.evident(ms)?t.company:recon::noCompany};
        const uint16_t which=lookout::drives::toldBy(list,h);
        if(!which)return;
        met.insert(nameOf(t.radio(),t.address));route->heard(h,which,.5,.5,-60,"12:00",lookout::drives::hisAlone(list,h,which));
    };
    if(m.mine>=0)app->alerts().mine().add(m.things[m.mine].address);
    app->tick(100);
    const auto read=[&](const std::string& text){auto* to=own->spare();assert(to);Parser parser(*to);parser.take(text.data(),text.size());parser.end();own->use();};
    if(listed && !m.listAt)read(m.list);
    Run out;SoundPick pick;std::map<uint32_t,std::string> known;uint32_t lit=lights(*app),taken=app->notices().posted(),lost=0,told=app->noticesTold();
    SoundPick::Now now;now.volume=50;now.sound=true;pick.step(now);
    const auto who=[&](uint32_t tag) {
        if(const auto* row=app->alerts().findMatch(tag))known[tag]=nameOf(row->ble?1:std::strcmp(row->kind,"WIFI")?2:0,row->address);
        return known.count(tag)?known[tag]:std::to_string(tag);
    };
    for(uint32_t ms=1000;ms<m.end+60000;ms+=m.step) {
        if(listed && m.listAt && ms>=m.listAt && ms<m.listAt+m.step)read(m.list);
        if(listed && m.secondAt && ms>=m.secondAt && ms<m.secondAt+m.step)read(m.second);
        link.now=ms;cameAlong=m.alongAt && ms>=m.alongAt;
        // What each table is handed at its own pace, and all of it published.
        const auto due=[&](uint32_t every,uint32_t at){return ms%every<m.step && ms>=at;};
        if(due(3000,1000)) {
            std::vector<lookout::NetworkTracker::Sighting> heard;
            for(const auto& t:m.things)if(t.radio()==0 && t.here(ms)) {
                const bool evident=t.evident(ms);lookout::NetworkTracker::Sighting s{{},t.shows(ms),6,20,1,-60};passed(t,ms);
                std::memcpy(s.bssid,t.address,6);if(t.kind==DroneNet && evident)s.flags=recon::networkRemoteId;heard.push_back(s);
            }
            assert(networks.pass(heard.data(),heard.size(),ms));
        }
        using D=lookout::DeviceTracker::Sighting;
        if(due(2000,1000)) {
            std::vector<D> heard;for(const auto& t:m.things)if(t.radio()==1 && t.here(ms)){D d{{},t.name.c_str(),t.kind==Tag,t.evident(ms)?t.company:recon::noCompany,-60};std::memcpy(d.address,t.address,6);heard.push_back(d);passed(t,ms);}
            assert(devices.pass(heard.data(),heard.size(),ms));
        }
        if(due(5000,1000)) {
            std::vector<D> asks,joins;
            for(const auto& t:m.things)if(t.radio()==2 && t.here(ms)) {
                D d{{},t.shows(ms),t.kind==MedClient,recon::noCompany,-60};std::memcpy(d.address,t.address,6);
                if(t.asking(ms))asks.push_back(d);
                if(t.joins && ms>=t.joinsAt){d.name="0200700000A1";d.service=11;joins.push_back(d);}
            }
            assert(probes.pass(asks.data(),asks.size(),ms) && clients.pass(joins.data(),joins.size(),ms));
        }
        for(const auto& s:m.said)if(ms>=s.ms && ms<s.ms+m.step && (s.plain.entry || (listed && s.own))) {
            app->managerTold(listed?s.his:s.plain,app->listSum(),ms);known[told::keySpace|s.plain.number]=nameOf(m.things[s.what].radio(),s.plain.address);
        }
        for(const auto& p:m.plain)if(ms>=p.ms && ms<p.ms+m.step){if(p.mapped)app->mappedAhead(false,false,true);else app->tell("CARD","TIDY");}
        app->tick(ms);
        uint8_t frame[nl::maxFrame];const uint8_t from[3]={1,2,3};
        if(const auto size=link.teller.step(frame,sizeof frame,0,from,app->listSum(),ms);size && ms%12500>=6500)assert(link.hand.take(frame,size,from,ms));
        for(told::Heard::One one;link.hand.next(one);)if(!told::hisAlone(one.alert))
            out.arrived.push_back({ms,nameOf(one.alert.radio==nl::AlertWifi?0:one.alert.radio==nl::AlertBluetooth?1:2,one.alert.address),one.alert.entry,told::ofHis(one.alert)?told::levelOfHis(one.alert):one.alert.level});
        if(ms%10000<m.step) {
            out.rows.emplace_back();
            // A pack of trucks is one line for whichever of them stands for it, and his has a line of its own: not looked at here.
            for(std::size_t i=0;const auto* row=app->alerts().listed(i);++i)if(!lookout::trucks::grouped(row->why))
                out.rows.back()[nameOf(row->ble?1:std::strcmp(row->kind,"WIFI")?2:0,row->address)]=row->evidence;
        }
        // As the boards do after it: the sound and the light.
        now.alerts=app->alertsTold();now.warns=app->warnsTold();now.notices=lights(*app);now.nowMs=ms;
        const auto n=inFront(*app);
        out.ticks.push_back({n.tag?who(n.tag):n.title,n.message,n.role,n.act==App::OpenNoticeMatch,app->mappedShown(),app->notices().empty(),false,lights(*app)!=lit,app->bannerShown(),pick.step(now),{}});lit=lights(*app);
        if(const auto& line=app->notices();!line.empty() && line.front().act==App::OpenNoticeMatch && line.front().tag!=n.tag)out.ticks.back().under=who(line.front().tag);
        // The alerts that came into the line.
        // (Not seen by this: a truck told and taken down again in the one turn, and what came with the line full.)
        auto q=app->notices();uint32_t number=q.posted()-static_cast<uint32_t>(q.size());out.ticks.back().unseen=number>taken || q.dropped()!=lost;lost=q.dropped();
        for(;!q.empty();q.pop(),++number)if(number>=taken && q.front().act==App::OpenNoticeMatch)
            out.posted.push_back({ms,who(q.front().tag),static_cast<uint8_t>(q.front().role==skateboard::Role::Danger?2:1),!std::strcmp(q.front().message,"NEAR AGAIN")});
        // With no list, no more than were told: the others came again behind something heard, when the line was put in order.
        if(!listed)while(!out.posted.empty() && out.posted.back().ms==ms && std::count_if(out.posted.begin(),out.posted.end(),[&](const Posted& p){return p.ms==ms;})>app->noticesTold()-told)out.posted.pop_back();
        taken=app->notices().posted();told=app->noticesTold();
    }
    out.more=route->more;out.told=met.size();for(std::size_t i=0;i<route->markCount;++i)out.marks.insert(nameOf(route->marks[i].bluetooth,route->marks[i].address));
    return out;
}
// Each time one thing had the bar without a break.
struct Bar {std::string who;std::size_t from,ticks;bool high,stay;};
std::vector<Bar> bars(const Run& r) {
    std::vector<Bar> all;
    for(std::size_t i=0;i<r.ticks.size();++i) {
        Tick t=r.ticks[i];if(!t.alert)continue;                                       // Under a mapped reader's bar too, on Home, which says it there.
        // One of his in the place of a mapped reader's bar, over one of Lookout's that Home says and that has no bar there.
        if(!t.under.empty() && !(i && r.ticks[i-1].who==t.under && r.ticks[i-1].drawn && !r.ticks[i-1].mapped)){t.who=t.under;if(i && r.ticks[i-1].who==t.under)t.says=r.ticks[i-1].says;}
        const bool stay=t.says=="NEAR AGAIN";
        if(!all.empty() && all.back().who==t.who && all.back().stay==stay && all.back().from+all.back().ticks==i)++all.back().ticks;
        else all.push_back({t.who,i,1,true,stay});
        all.back().high&=t.role==skateboard::Role::Danger;
    }
    return all;
}
const char* toneName(SoundPick::Tone t) {return t==SoundPick::Tone::Alert?"three notes":t==SoundPick::Tone::Warn?"two notes":t==SoundPick::Tone::Notice?"one note":"none";}

unsigned wrong=0,whole=0;       // `whole`: mixes whose sounds were held to the end.
void bad(uint32_t seed,const Mix& m,std::size_t tick,const std::string& what) {
    if(++wrong<=12)std::printf("mix %u, TELL ME %u, at %.2f s: %s\n",seed,m.tellMe,(1000+tick*m.step)/1000.0,what.c_str());
}
void hold(uint32_t seed,const Mix& m) {
    const Run none=run(m,false),with=run(m,true);assert(none.ticks.size()==with.ticks.size());
    // Each bar of Lookout's own, first to last: up by then, for as long, as high.
    auto theirs=bars(with);
    for(const auto& bar:bars(none)) {
        bool found=false;
        for(auto& b:theirs)if(b.who==bar.who && b.stay==bar.stay && b.ticks>=bar.ticks && (b.high || !bar.high) && b.from<=bar.from && b.from+b.ticks>=bar.from+bar.ticks) {
            b.ticks=0;found=true;break;                         // One bar with a list is not two without.
        }
        if(!found)bad(seed,m,bar.from,"the bar of "+bar.who+" is late, lower, shorter than "+std::to_string(bar.ticks*m.step/1000)+" s or missing");
    }
    // Every row of ALERTS, as high; every mark of the drive, and that there were more; and each thing said on, there at the same moment.
    for(std::size_t i=0;i<none.rows.size();++i)for(const auto& row:none.rows[i])
        if(const auto at=with.rows[i].find(row.first);at==with.rows[i].end() || at->second<row.second)bad(seed,m,i*10000/m.step,"the row of "+row.first+" is lower or missing in ALERTS");
    for(const auto& one:none.marks)if(!with.marks.count(one))bad(seed,m,0,"the drive's mark of "+one+" is missing");
    for(const Run* drive:{&none,&with})if(drive->more!=(drive->told>lookout::drives::Route::mostMarks) || drive->marks.size()!=std::min(drive->told,lookout::drives::Route::mostMarks))
        bad(seed,m,0,"a drive that met "+std::to_string(drive->told)+" has "+std::to_string(drive->marks.size())+" marks"+(drive->more?" and more":""));
    if(!(none.arrived==with.arrived))bad(seed,m,0,"the other board is told "+std::to_string(with.arrived.size())+" of Lookout's own in place of "+std::to_string(none.arrived.size())+", or at another time");
    // A mapped reader's bar is there as it is told, when nothing heard has just had the bar, for four seconds, or something heard is drawn in its place: never an empty place, on
    // Home either, which draws no bar for what its band says.
    for(const Run* one:{&none,&with})for(const auto& p:m.plain)if(p.mapped)for(std::size_t i=0;i<one->ticks.size();++i)
        if(const uint32_t ms=1000+static_cast<uint32_t>(i)*m.step;ms>=p.ms && ms<p.ms+4000-m.step && !one->ticks[i].drawn && i && (ms<p.ms+m.step?!one->ticks[i-1].alert:one->ticks[i-1].mapped))
            bad(seed,m,i,"no bar at all where a mapped reader's was due");
    // What sounds, worked out from what was heard: a thing on his list as it is first heard, or again after two minutes; one
    // of Lookout's own when it comes into the line with no list, unless it has sounded as his since it was last away and
    // Lookout's list tells it for the first time since.
    struct State {uint32_t heardAt=0,toldAt=0,joinedAt=0;uint8_t sounded=0;bool toldHis=false,kept=false,known=false,raised=false,told=false,shown=false;};std::vector<State> state(m.things.size());
    OwnWatch own;const auto read=[&](const std::string& text){auto* to=own.spare();Parser parser(*to);parser.take(text.data(),text.size());parser.end();own.use();};
    if(!m.listAt)read(m.list);
    bool sure=true;std::vector<std::string> waits;                                          // The newest of his, until one of them has had the bar.
    for(std::size_t i=0;i<with.ticks.size();++i) {
        const uint32_t ms=1000+static_cast<uint32_t>(i)*m.step;const auto within=[&](uint32_t at){return at && ms>=at && ms<at+m.step;};
        if(within(m.listAt))read(m.list);
        if(within(m.secondAt)) {
            const uint32_t was=own.sum();read(m.second);
            if(own.sum()!=was)for(auto& s:state){s.kept=false;if(s.toldHis){s.toldHis=false;s.sounded=0;}}
        }
        uint8_t due=0;std::vector<std::string> hisNow;sure=sure && !none.ticks[i].unseen;
        const auto name=[&](std::size_t n){return nameOf(m.things[n].radio(),m.things[n].address);};
        for(std::size_t n=0;n<m.things.size();++n) {
            const Thing& t=m.things[n];State& s=state[n];const int radio=t.radio();
            const bool pass=ms%(radio==0?3000:radio==1?2000:5000)<m.step && t.here(ms);
            const bool asks=pass && radio==2 && t.asking(ms),joins=pass && radio==2 && t.joins && ms>=t.joinsAt,address=own.address(t.address),evident=t.evident(ms);
            const bool heard=radio==2?asks || (joins && address):pass;                 // Of what CLIENTS has, his address= lines alone are looked for.
            // By name, once it has shown it: what a table keeps of a name it keeps.
            const bool byName=evident && own.name(radio==1?OwnEntry::Ble:OwnEntry::Wifi,t.shows(ms)) && (radio!=2 || asks);
            // Two minutes unheard, and it is new again. Close to that, or with only another board to have heard it since, or told by
            // that board twice so far apart or in the turn a list is read, the pages may call it either: what sounds is not held
            // to anything from there on.
            const auto hears=[&](uint32_t& at) {
                const uint32_t last=std::max(s.heardAt,s.toldAt);
                if(s.known && ms-s.heardAt>=108000 && ms-last<122000)return false;
                if(!s.known || ms-last>=122000)s.sounded=0,s.toldHis=s.raised=s.told=false;
                s.known=true;at=ms;return true;
            };
            bool his=false,said=false,saidHis=false;const bool wasHis=s.toldHis;
            for(const auto& from:m.said)if(from.what==static_cast<int>(n) && within(from.ms) && (from.plain.entry || from.own)) {
                sure=sure && !(s.toldAt && ms-s.toldAt>=108000) && hears(s.toldAt) && !within(m.listAt) && !within(m.secondAt);his|=from.own;saidHis|=from.own;said=true;
            }
            if(heard){sure=sure && hears(s.heardAt);if(pass && (radio!=2 || asks))his|=s.kept|=address || byName;his|=address;}   // What a table marked as his stays so, whatever it shows after.
            // CLIENTS has no mark: one heard joined in the round before a list was read is his by the next table.
            if(radio==2 && ms%5000<m.step && address && s.joinedAt && s.joinedAt+5000==ms)his=true;
            if(joins)s.joinedAt=ms;
            const bool mine=static_cast<int>(n)==m.mine;
            if(his && !s.toldHis){s.toldHis=true;if(!mine && m.tellMe<2){hisNow.push_back(name(n));if(s.sounded<2)due=2;}}
            // Lookout's own, as it came into the line with no list. (What another board tells comes before what is heard here.)
            for(const auto& p:none.posted)if(p.ms==ms && p.who==name(n) && (p.stay || !(said?wasHis:s.toldHis) || s.sounded<2 || s.told))due=std::max(due,(said?saidHis:s.toldHis) && !mine?uint8_t(2):p.level);
            for(const auto& p:none.posted)if(p.ms==ms && p.who==name(n))s.sounded=std::max(s.sounded,p.level),s.told=true;
            // A table tells its worst, once: what came up in it beside that has sounded with it.
            // (But for a truck, which is left to the next truck.)
            const uint8_t level=t.kind==TruckNet?0:t.entry()==0?0:t.entry()==4 || t.entry()==6?1:2;
            s.shown|=evident && (radio==2?asks:pass) && !(t.elseAt && ms>=t.elseAt);       // What it is known by stands, whatever it shows after.
            if(level && s.shown && (radio==2?asks:pass) && !s.raised) {
                s.raised=true;
                if(!mine && level>m.tellMe)for(const auto& p:none.posted)if(p.ms==ms && p.who[0]=='0'+radio){if(s.sounded<level)due=std::max(due,level);s.sounded=std::max(s.sounded,level);s.told=true;break;}
            }
            if(s.toldHis && !mine && m.tellMe<2)s.sounded=2;
        }
        const auto& t=with.ticks[i];const auto& before=none.ticks[i];
        const bool plainNow=before.light && [&]{for(const auto& p:m.plain)if(!p.mapped && within(p.ms))return true;return false;}();
        const auto want=due==2?SoundPick::Tone::Alert:due==1?SoundPick::Tone::Warn:plainNow?SoundPick::Tone::Notice:SoundPick::Tone::None;
        if(sure && t.tone!=want)bad(seed,m,i,std::string("it sounds ")+toneName(t.tone)+", and "+toneName(want)+" is due");
        if(sure && t.light!=(due || plainNow))bad(seed,m,i,t.light?"a light for nothing new":"no light for something new");
        if(t.mapped && t.alert && m.away)bad(seed,m,i,"a mapped reader's bar over something heard");
        // One of his is up in the turn it is heard when nothing is in the line, or in the turn after the line is empty.
        // (A truck may have been passed over in the line since, with a newer one of his waiting: either will do.)
        if(!hisNow.empty() && (hisNow.back()[3]=='C' || hisNow.back()[3]=='D'))waits.insert(waits.end(),hisNow.begin(),hisNow.end());
        else if(!hisNow.empty())waits=hisNow;
        // Its own, or its place in the line; or it was up already as another list with it on was read.
        for(const auto* now:{&t,&with.ticks[i?i-1:0]})if(now->alert && !now->mapped && std::find(waits.begin(),waits.end(),now->who)!=waits.end())waits.clear();
        if(!waits.empty() && t.alert && !t.mapped && t.lineFree)waits.clear();
        if(sure && !waits.empty() && t.lineFree && !t.mapped && !(i && !with.ticks[i-1].lineFree) && !t.alert)bad(seed,m,i,waits.back()+" of his waits, and nothing has the bar");
    }
    whole+=sure;
}
}
int main(int argc,char** argv) {
    {   // A tracker of his told as he lists it, and as staying only when it is heard after its ten minutes: not by a row that has got as old.
        for(const uint32_t last:{602000u,604000u}) {
            Mix m;m.end=640000;m.step=500;m.list="address=02:00:70:00:00:01\n";
            Thing t{};t.kind=Tag;t.address[0]=2;t.address[2]=0x70;t.address[5]=1;t.company=0x0ABC;t.from=2000;t.to=last;m.things.push_back(t);
            unsigned stays=0;for(const auto& p:run(m,true).posted)stays+=p.stay;
            assert(stays==(last==604000u));hold(0,m);
        }
    }
    // Each room by itself, and each way his list once changed something of Lookout's own. The mixes find most of them; these name them.
    const auto thing=[](Kind kind,uint8_t last,uint32_t from,uint32_t to) {
        Thing t{};t.kind=kind;t.address[0]=2;t.address[2]=kind==CamNet || kind==CamClient?0x5E:0x70;t.address[4]=static_cast<uint8_t>(last/250);t.address[5]=last;t.from=from;t.to=to;
        t.name=kind==MedNet || kind==MedClient?"BENCH MED":kind==PlainNet || kind==PlainClient?"CPD-UNIT":"";if(kind==Tag)t.company=0x0ABC;return t;
    };
    const auto street=[&](Mix& m,unsigned many,uint32_t from,uint32_t every,uint32_t stays,Kind kind=PlainNet) {
        for(unsigned i=0;i<many;++i) {
            auto t=thing(kind,0,from+i*every,from+i*every+stays);t.address[2]=kind==PlainNet?0x71:0x74;t.address[4]=static_cast<uint8_t>(1+i/250);t.address[5]=static_cast<uint8_t>(i%250);m.things.push_back(t);
        }
    };
    const auto holds=[&](const char* what,const Mix& m,bool enough){hold(0,m);if(wrong || !enough){std::printf("%s\n",what);assert(false);}};
    const auto toldOf=[&](const Mix& m,bool listed,const std::string& who){unsigned n=0;for(const auto& p:run(m,listed).posted)n+=p.who==who;return n;};
    {   // Known by one name, and back by another after two minutes: told again as what it was, behind plain notices, before the next of his.
        for(const Kind kind:{CamClient,MedClient,MedNet}) {
            Mix m;m.end=180000;m.away=true;m.list="address=02:00:70:00:00:01\naddress=02:00:5E:00:00:01\nwifi=CPD-*\n";
            auto t=thing(kind,1,1000,9000);t.asks=true;t.back=150000;t.backTo=160000;t.elseAt=100000;m.things={t,thing(PlainNet,2,151000,160000)};
            for(uint32_t at=147000;at<149000;at+=500)m.plain.push_back({at,false});
            holds("back by another name",m,toldOf(m,true,nameOf(t.radio(),t.address))==2);
        }
    }
    {   // More of his heard at once than there are places in what is remembered: a camera of both lists is told once, and the next one at once.
        Mix m;m.end=120000;m.list="wifi=CPD-*\naddress=02:00:5E\n";m.things={thing(CamNet,1,1000,120000),thing(CamNet,2,60000,120000)};street(m,300,1000,0,119000);
        holds("300 of his",m,toldOf(m,true,"0 5E000001")==1);
    }
    {   // A tracker's sign first shown by a thing of his that has been about for eleven minutes: its stay begins there.
        Mix m;m.end=690000;m.step=500;m.list="address=02:00:70:00:00:01\n";auto t=thing(Tag,1,5000,690000);t.evidentAt=660000;m.things={t,thing(CamNet,2,662000,690000)};
        holds("a sign shown late",m,!toldOf(m,true,"1 70000001"));
    }
    {   // One of his that has come along by more than the clock: at the same table as with no list.
        Mix m;m.end=300000;m.step=500;m.alongAt=241000;m.list="address=02:00:70:00:00:01\n";m.things={thing(Tag,1,5000,300000)};
        holds("come along",m,toldOf(m,true,"1 70000001")==1);
    }
    {   // A camera beside twenty of his in one table: the other board is told of it, as soon.
        Mix m;m.end=30000;m.list="wifi=CPD-*\n";m.things={thing(CamNet,1,1000,30000)};street(m,20,1000,0,20000);
        holds("said on beside twenty of his",m,run(m,true).arrived.size()==1);
    }
    {   // Told of a camera by the other board, then of a street of its own list's: heard here, the camera is not told a second time.
        Mix m;m.end=60000;m.list="address=02:00:73\n";m.things={thing(CamNet,1,40000,60000)};
        const auto says=[&](uint32_t at,uint8_t number,uint16_t entry,uint8_t level,const uint8_t* address) {
            Said s{};s.ms=at;s.own=entry==OwnWatch::onLink;s.what=0;auto& p=s.plain;p.number=number;p.radio=nl::AlertWifi;p.entry=entry;p.level=level;p.channel=6;p.signal=-60;std::memcpy(p.address,address,6);s.his=p;if(s.own)s.plain.entry=0;m.said.push_back(s);
        };
        says(2000,1,1,nl::AlertHigh,m.things[0].address);
        for(uint8_t i=0;i<8;++i){const uint8_t a[6]={2,0,0x73,0,0,i};says(14000+i*1000u,static_cast<uint8_t>(10+i),OwnWatch::onLink,told::HisLevel,a);}
        const auto with=run(m,true),none=run(m,false);
        const auto heard=[](const Run& r){unsigned n=0;for(const auto& t:r.ticks)n+=t.tone==SoundPick::Tone::Alert;return n;};
        unsigned again=0;for(const auto& p:with.posted)again+=p.who=="0 5E000001";
        if(again!=1 || heard(none)!=1 || heard(with)!=9){std::printf("told by the other board, then eight of its list: %u, %u, %u\n",again,heard(none),heard(with));assert(false);}
    }
    {   // A MED heard here, told as one of his by the other board while it is heard, and back: its own bar and notes, as with no list there.
        Mix m;m.end=200000;m.list="address=02:00:73\n";auto t=thing(MedNet,1,1000,9000);t.back=160000;t.backTo=170000;m.things={t};
        Said s{};s.ms=100000;s.own=true;s.what=0;auto& p=s.plain;p.number=1;p.radio=nl::AlertWifi;p.entry=6;p.level=nl::AlertWarn;p.channel=6;p.signal=-60;std::memcpy(p.address,t.address,6);s.his=p;s.his.level=nl::AlertHigh;s.his.marks|=told::OnHisList|told::MedOnLookouts;m.said={s};
        const auto notes=[&](bool listed){unsigned n=0;for(const auto& at:run(m,listed).ticks)n+=at.tone!=SoundPick::Tone::None && at.who=="0 70000001";return n;};
        const unsigned with=notes(true),none=notes(false);
        if(with!=3 || none!=2 || toldOf(m,true,"0 70000001")!=2){std::printf("a MED the other board told as his: %u notes, %u with no list\n",with,none);assert(false);}
    }
    {   // Joined all the while, and asking again after two minutes: it sounds and lights the screen again.
        Mix m;m.end=200000;m.list="address=02:00:5E\n";auto t=thing(CamClient,1,1000,200000);t.asks=t.joins=true;t.muteAt=9000;t.muteTo=149000;m.things={t};
        unsigned notes=0;for(const auto& at:run(m,true).ticks)notes+=at.tone==SoundPick::Tone::Alert && at.light;
        holds("joined, and asking again",m,notes==2);
    }
    {   // A camera that nobody acknowledged, and then more of his than NEARBY and ALERTS hold together: its row stays.
        Mix m;m.end=180000;m.away=true;m.list="wifi=CPD-*\n";m.things={thing(CamNet,1,1000,5000)};street(m,900,10000,180,4000);
        holds("a street of 900 of his",m,run(m,true).rows.back().count("0 5E000001")==1);
    }
    {   // ALERTS full of what nobody acknowledged, none of it his, and NEARBY gone on to others, and then what the other board tells of its list: that is not kept.
        Mix m;m.end=180000;m.away=true;m.list="address=02:00:73\n";street(m,128,1000,100,4000,MedNet);street(m,900,20000,160,4000);
        for(uint8_t i=0;i<9;++i) {
            Said s{};s.ms=170000+i*500u;s.own=true;s.what=0;auto& p=s.his;p.number=static_cast<uint16_t>(10+i);p.radio=nl::AlertWifi;p.entry=OwnWatch::onLink;p.level=told::HisLevel;p.channel=6;p.signal=-60;
            const uint8_t a[6]={2,0,0x73,0,0,i};std::memcpy(p.address,a,6);s.plain=p;s.plain.entry=0;m.said.push_back(s);
        }
        const auto none=run(m,false),with=run(m,true);bool kept=none.rows.back().size()==128;
        for(const auto& row:none.rows.back())kept&=with.rows.back().count(row.first)>0;
        if(!kept){std::printf("ALERTS full, and the other board's list: %zu rows, %zu with no list\n",with.rows.back().size(),none.rows.back().size());assert(false);}
    }
    {   // Forty of his along a drive and then a camera: it has its mark, his give way, and the page says that there were more.
        Mix m;m.end=60000;m.list="wifi=CPD-*\n";street(m,40,1000,500,5000);m.things.push_back(thing(CamNet,1,50000,58000));
        const auto with=run(m,true);holds("a drive past forty of his",m,with.marks.count("0 5E000001") && with.more && with.marks.size()==lookout::drives::Route::mostMarks);
    }
    {   // On Home, whose band says the camera: a mapped reader's bar has the empty place, whichever came first, and with a list of his.
        for(const uint32_t at:{9000u,17000u}) {
            Mix m;m.end=60000;m.list="wifi=CPD-*\n";m.things={thing(CamNet,1,10000,60000)};m.plain={{at,true}};
            unsigned shown=0;for(const auto& t:run(m,false).ticks)shown+=t.mapped && t.drawn;
            holds("a mapped reader on Home",m,shown*m.step>=3500);
        }
    }
    // One mix by its seed, or as many as take a few seconds.
    const uint32_t first=argc>1?static_cast<uint32_t>(std::atoi(argv[1])):1,count=argc>2?static_cast<uint32_t>(std::atoi(argv[2])):argc>1?1:1500;
    for(uint32_t seed=first;seed<first+count;++seed)hold(seed,mixOf(seed));
    if(wrong)std::printf("%u wrong\n",wrong);
    assert(!wrong);
    std::printf("own rule test passed: %u mixes, each with a list and without; the sounds of %u to the end\n",count,whole);
}
